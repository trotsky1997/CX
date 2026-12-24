// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <yaml.h>

#include <algorithm>
#include <map>
#include <set>
#include <string>

namespace cx::upstream_native {
namespace {

// Decode static YAML into JSON without invoking recipe code. Scalars remain
// strings so that versions, URLs, and checksums retain their exact spelling.
class StaticYaml {
    yaml_parser_t parser_{};
    yaml_document_t document_{};
    bool parser_ready_ = false;
    bool document_ready_ = false;
    std::set<const yaml_node_t*> active_;
    std::size_t visits_ = 0;

    bool decode(yaml_node_t* node, Json& value, unsigned depth) {
        if (!node || depth > 64 || ++visits_ > 100000 ||
            !active_.insert(node).second) return false;
        bool ok = true;
        switch (node->type) {
        case YAML_SCALAR_NODE:
            value = string(reinterpret_cast<const char*>(node->data.scalar.value),
                           node->data.scalar.length);
            break;
        case YAML_SEQUENCE_NODE:
            value = Json::array();
            for (auto item = node->data.sequence.items.start;
                 item != node->data.sequence.items.top && ok; ++item) {
                Json child;
                ok = decode(yaml_document_get_node(&document_, *item), child, depth + 1);
                if (ok) value.push_back(std::move(child));
            }
            break;
        case YAML_MAPPING_NODE:
            value = Json::object();
            for (auto pair = node->data.mapping.pairs.start;
                 pair != node->data.mapping.pairs.top && ok; ++pair) {
                auto* key = yaml_document_get_node(&document_, pair->key);
                if (!key || key->type != YAML_SCALAR_NODE) { ok = false; break; }
                string name(reinterpret_cast<const char*>(key->data.scalar.value),
                            key->data.scalar.length);
                Json child;
                if (value.contains(name)) { ok = false; break; }
                ok = decode(yaml_document_get_node(&document_, pair->value), child, depth + 1);
                if (ok) value[name] = std::move(child);
            }
            break;
        default:
            ok = false;
        }
        active_.erase(node);
        return ok;
    }

public:
    explicit StaticYaml(const string& text) {
        parser_ready_ = yaml_parser_initialize(&parser_) != 0;
        if (!parser_ready_) return;
        yaml_parser_set_input_string(&parser_,
            reinterpret_cast<const unsigned char*>(text.data()), text.size());
        document_ready_ = yaml_parser_load(&parser_, &document_) != 0;
    }
    StaticYaml(const StaticYaml&) = delete;
    StaticYaml& operator=(const StaticYaml&) = delete;
    ~StaticYaml() {
        if (document_ready_) yaml_document_delete(&document_);
        if (parser_ready_) yaml_parser_delete(&parser_);
    }
    bool read(Json& value) {
        return document_ready_ && decode(yaml_document_get_root_node(&document_), value, 0);
    }
};

struct RecipeFiles {
    string config_path;
    string config_text;
    bool has_config = false;
    std::set<string> folders;
    std::map<string, string> source_paths;
};

// Match complete path components, including snapshots with a root prefix.
bool recipe_path(const string& path, string& name, string& relative) {
    std::size_t start = 0;
    while ((start = path.find("recipes/", start)) != string::npos) {
        if (start == 0 || path[start - 1] == '/') break;
        ++start;
    }
    if (start == string::npos) return false;
    const auto name_start = start + 8;
    const auto slash = path.find('/', name_start);
    if (slash == string::npos || slash == name_start || slash + 1 == path.size()) return false;
    name = path.substr(name_start, slash - name_start);
    relative = path.substr(slash + 1);
    return true;
}

bool yaml_file(const string& name, const string& stem) {
    return name == stem + ".yml" || name == stem + ".yaml";
}

string scalar_string(const Json& obj, const char* key) {
    if (!obj.is_object() || !obj.contains(key) || obj[key].is_null()) return {};
    if (obj[key].is_string()) return obj[key].get<string>();
    return obj[key].dump();
}

// Prefer the conventional .yml spelling when both extensions are supplied.
void select_source(RecipeFiles& files, const string& folder, const string& path) {
    auto it = files.source_paths.find(folder);
    if (it == files.source_paths.end() ||
        (path.size() >= 4 && path.substr(path.size() - 4) == ".yml" &&
         it->second.size() >= 5 && it->second.substr(it->second.size() - 5) == ".yaml"))
        files.source_paths[folder] = path;
}

// Length-prefixed components keep opaque revision and package IDs distinct
// even when they contain Conan reference delimiters.
string coordinate_part(const string& value) {
    return std::to_string(value.size()) + ":" + value;
}

string remote_coordinate(const string& ref, const string& revision,
                         const string* package_id = nullptr,
                         const string& package_revision = {}) {
    string result = "remote:" + coordinate_part(ref) + coordinate_part(revision);
    if (package_id)
        result += "binary:" + coordinate_part(*package_id) + coordinate_part(package_revision);
    else
        result += "recipe";
    return result;
}

// Each explicitly supplied binary role replaces its corresponding recipe
// role. Roles absent from the binary are inherited independently.
Json remote_requirements(const Json& item, const Json& inherited = Json::object()) {
    Json roles = inherited.is_object() ? inherited : Json::object();
    for (const char* role : {"requires", "build_requires", "tool_requires", "test_requires"}) {
        if (item.is_object() && item.contains(role)) {
            roles[role] = Json::array();
            if (!item[role].is_array()) continue;
            for (const auto& requirement : item[role]) {
                if (!requirement.is_string()) continue;
                const string ref = requirement.get<string>();
                const auto slash = ref.find('/');
                if (slash != string::npos && slash != 0 && slash + 1 < ref.size())
                    roles[role].push_back({{"name", ref.substr(0, slash)},
                        {"requirement", ref.substr(slash + 1)}, {"role", role}});
            }
        }
    }
    return roles;
}

Json flatten_requirements(const Json& roles) {
    Json dependencies = Json::array();
    for (const char* role : {"requires", "build_requires", "tool_requires", "test_requires"}) {
        if (!roles.contains(role)) continue;
        for (const auto& dependency : roles.at(role)) dependencies.push_back(dependency);
    }
    return dependencies;
}

// Accept source-provided remote search results and explicit recipe inventories.
// Binary IDs and revisions are opaque provider identities and retain their spellings.
void collect_remote_results(const Json& document, const string& path, CollectionBuilder& out) {
    if (!document.is_object()) return;
    for (const char* collection : {"results", "recipes"}) {
        if (!document.contains(collection)) continue;
        if (!document[collection].is_array()) {
            out.issue(path, "invalid_remote_inventory", string(collection) + " must be an array.");
            continue;
        }
        for (const auto& item : document[collection]) {
            string ref, name, version, revision;
            Json variant = Json::object(), metadata = Json::object();
            if (item.is_string()) ref = item.get<string>();
            else if (item.is_object()) {
                ref = scalar_string(item, "reference");
                if (ref.empty()) ref = scalar_string(item, "ref");
                name = scalar_string(item, "name");
                version = scalar_string(item, "version");
                revision = scalar_string(item, "revision");
                if (revision.empty()) revision = scalar_string(item, "recipe_revision");
                if (item.contains("variant")) variant = item["variant"];
                if (item.contains("metadata") && item["metadata"].is_object()) metadata = item["metadata"];
            }
            if (!ref.empty()) {
                const auto slash = ref.find('/');
                if (slash == string::npos || slash == 0) continue;
                name = ref.substr(0, slash);
                const auto end = ref.find_first_of("@#:", slash + 1);
                version = ref.substr(slash + 1, end == string::npos ? string::npos : end - slash - 1);
                const auto marker = ref.find('#', slash + 1);
                if (marker != string::npos) {
                    const auto stop = ref.find(':', marker + 1);
                    if (revision.empty())
                        revision = ref.substr(marker + 1, stop == string::npos ? string::npos : stop - marker - 1);
                    ref.erase(marker);
                }
            }
            if (name.empty() || version.empty()) {
                out.issue(path, "missing_remote_identity", "Remote recipe has no name or version.");
                continue;
            }
            if (ref.empty()) ref = "conancenter/" + name + "/" + version;
            metadata["provider"] = "conancenter";
            metadata["reference"] = ref;
            if (variant.empty()) variant = {{"kind", "recipe"}};
            const Json roles = remote_requirements(item);
            const string native_id = remote_coordinate(ref, revision);
            out.add(name, version, native_id, revision.empty() ? Json() : Json(revision),
                    variant, flatten_requirements(roles), metadata, path);
            if (!item.is_object() || !item.contains("packages")) continue;
            const auto& packages = item["packages"];
            if (!packages.is_array()) {
                out.issue(path, "invalid_remote_packages", "Remote recipe packages must be an array.");
                continue;
            }
            for (const auto& package : packages) {
                if (!package.is_object()) continue;
                string id = scalar_string(package, "package_id");
                if (id.empty()) id = scalar_string(package, "id");
                if (id.empty()) {
                    out.issue(path, "missing_package_id", "Remote binary has no package ID.");
                    continue;
                }
                string package_revision = scalar_string(package, "package_revision");
                if (package_revision.empty()) package_revision = scalar_string(package, "revision");
                const string package_ref = ref + (revision.empty() ? string{} : "#" + revision) +
                    ":" + id + (package_revision.empty() ? string{} : "#" + package_revision);
                Json binary{{"kind", "binary"}, {"package_id", id}};
                for (const char* field : {"settings", "options"})
                    if (package.contains(field)) binary[field] = package.at(field);
                Json binary_revision = {{"recipe_revision", revision}, {"package_id", id}};
                if (!package_revision.empty()) binary_revision["package_revision"] = package_revision;
                Json binary_metadata{{"provider", "conancenter"}, {"reference", package_ref}, {"recipe_reference", ref}};
                if (package.contains("metadata")) binary_metadata["remote"] = package.at("metadata");
                out.add(name, version, remote_coordinate(ref, revision, &id, package_revision),
                        binary_revision, binary, flatten_requirements(remote_requirements(package, roles)),
                        binary_metadata, path);
            }
        }
    }
}

} // namespace

CollectionResult collect_conan(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder out(input, "conan", bounds);
    std::map<string, RecipeFiles> recipes;

    for (const auto& [path, text] : input.documents) {
        string name, relative;
        if (!recipe_path(path, name, relative)) continue;
        auto& files = recipes[name];
        if (yaml_file(relative, "config")) {
            if (!files.has_config || relative == "config.yml") {
                files.config_path = path;
                files.config_text = text;
                files.has_config = true;
            }
            continue;
        }
        const auto slash = relative.find('/');
        if (slash == string::npos) {
            if (yaml_file(relative, "conandata")) select_source(files, "", path);
            continue;
        }
        const string folder = relative.substr(0, slash);
        if (folder.empty()) continue;
        files.folders.insert(folder);
        if (yaml_file(relative.substr(slash + 1), "conandata"))
            select_source(files, folder, path);
    }

    std::map<string, Json> parsed_sources;
    std::set<string> invalid_sources;
    for (const auto& [name, files] : recipes) {
        const string base = "recipes/" + name;
        if (!files.has_config) {
            out.issue(base + "/config.yml", "missing_config", "No recipe versions configuration was supplied.");
            continue;
        }
        Json config;
        StaticYaml config_yaml(files.config_text);
        if (!config_yaml.read(config) || !config.is_object() ||
            !config.contains("versions") || !config["versions"].is_object()) {
            out.issue(files.config_path, "unsupported_config", "No supported static versions mapping was found.");
            continue;
        }
        for (auto it = config["versions"].begin(); it != config["versions"].end(); ++it) {
            const string version = it.key();
            const string folder = scalar_string(it.value(), "folder");
            if (version.empty()) continue;
            if (folder.find('/') != string::npos || folder.find('\\') != string::npos ||
                folder == ".." || folder == ".") {
                out.issue(files.config_path, "unsupported_folder", "Recipe folder must be a single relative path component.");
                continue;
            }
            const bool folder_present = folder.empty() || files.folders.count(folder) != 0;
            auto source = files.source_paths.find(folder);
            // Flat snapshots store conandata beside config. Use that layout
            // only when the selected folder has no supplied files.
            bool flat = false;
            if (source == files.source_paths.end() && !folder_present) {
                source = files.source_paths.find("");
                flat = source != files.source_paths.end();
            }
            Json metadata = Json::object();
            metadata["provider"] = "conancenter";
            metadata["folder"] = folder;
            metadata["sources"] = Json::object();
            metadata["recipe_folder_available"] = folder_present;
            metadata["source_data_available"] = false;
            if (flat) metadata["legacy_flat_source"] = true;
            if (source != files.source_paths.end()) {
                const string& path = source->second;
                if (!parsed_sources.count(path) && !invalid_sources.count(path)) {
                    Json data;
                    StaticYaml yaml(input.documents.at(path));
                    if (yaml.read(data) && data.is_object()) parsed_sources.emplace(path, std::move(data));
                    else {
                        invalid_sources.insert(path);
                        out.issue(path, "unsupported_sources", "Could not read the static conandata mapping.");
                    }
                }
                const auto data = parsed_sources.find(path);
                if (data != parsed_sources.end() && data->second.contains("sources") &&
                    data->second["sources"].is_object() && data->second["sources"].contains(version)) {
                    metadata["sources"][version] = data->second["sources"][version];
                    metadata["source_data_available"] = true;
                }
            }
            metadata["coverage"] = Json{{"recipe", true}, {"binaries", false},
                {"source_hashes_verified", false}, {"recipe_execution", false}};
            out.add(name, version, "conancenter/" + name + "/" + version, Json(),
                    Json{{"kind", "recipe"}, {"folder", folder}}, Json::array(), metadata,
                    files.config_path);
        }
    }

    for (const auto& [path, text] : input.documents) {
        if (path.size() < 5 || path.substr(path.size() - 5) != ".json") continue;
        string name, relative;
        if (recipe_path(path, name, relative)) continue;
        const Json document = Json::parse(text, nullptr, false);
        if (!document.is_discarded()) collect_remote_results(document, path, out);
    }
    for (const auto& document : input.metadata_inputs) {
        collect_remote_results(document, "remote", out);
    }
    return out.finish("recipes");
}

} // namespace cx::upstream_native
