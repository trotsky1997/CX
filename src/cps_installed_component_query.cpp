// SPDX-License-Identifier: Apache-2.0
#include "cps_installed_component_query.hpp"

#include <algorithm>
#include <cx/json_file.hpp>
#include <iterator>
#include <tuple>
#include <vector>

namespace cx::cps {
namespace {

Error query_error(string code, string message, const Path& source = {}) {
    return {std::move(code), std::move(message), source};
}

bool relative_manifest_path(const Path& path) {
    if (path.empty() || path.has_root_path() || path.filename().empty()) return false;
    const auto spelling = path.generic_string();
    if (spelling.find_first_of(":\\\r\n") != string::npos ||
        spelling.find('\0') != string::npos) return false;
    for (const auto& part : path) if (part == ".." || part == ".") return false;
    return true;
}

Result<void> ordinary_manifest_path(const Path& prefix, const Path& relative) {
    auto current = prefix;
    std::error_code ec;
    // Check the selected root and each descendant without accepting links.
    // This is preflight, not an atomic filesystem open/containment guarantee.
    auto directory = [&]() -> Result<void> {
        const auto status = fs::symlink_status(current, ec);
        if (!ec && fs::is_symlink(status))
            return std::unexpected(query_error("invalid-manifest-path", "Linked installation directory", current));
        if (ec || !fs::is_directory(current, ec))
            return std::unexpected(query_error("manifest-read-failed", "Cannot open installation manifest directory", current));
        return {};
    };
    if (auto checked = directory(); !checked) return checked;
    const auto end = relative.end();
    for (auto it = relative.begin(); it != end; ++it) {
        current /= *it;
        if (std::next(it) != end) {
            if (auto checked = directory(); !checked) return checked;
            continue;
        }
        const auto status = fs::symlink_status(current, ec);
        if (!ec && fs::is_symlink(status))
            return std::unexpected(query_error("invalid-manifest-path", "Linked installation manifest", current));
        if (ec || !fs::is_regular_file(current, ec))
            return std::unexpected(query_error("manifest-read-failed", "Installation manifest is not a readable regular file", current));
    }
    return {};
}

string field(const Json& object, const char* name, const string& fallback = {}) {
    if (!object.is_object() || !object.contains(name) || !object.at(name).is_string())
        return fallback;
    return object.at(name).get<string>();
}

struct Entry {
    string component;
    Strings components;
    string configuration;
    string path;
    string kind;
    bool borrowed;
    Json original;
};

bool valid_string_field(const Json& object, const char* name) {
    return !object.contains(name) || object.at(name).is_string();
}

} // namespace

Result<Json> installed_component_query(const Json& manifest,
                                      const InstalledComponentQuery& query) {
    if (!manifest.is_object() || !manifest.contains("package") ||
        !manifest.at("package").is_string() ||
        manifest.at("package").get<string>().empty() ||
        !manifest.contains("files") || !manifest.at("files").is_array())
        return std::unexpected(query_error("invalid-install-manifest",
            "The installation manifest must contain a package name and a files array."));

    for (const auto* key : {"version", "configuration"})
        if (!valid_string_field(manifest, key))
            return std::unexpected(query_error("invalid-install-manifest",
                "Manifest version and configuration must be strings."));

    const auto package = field(manifest, "package");
    const auto configuration = field(manifest, "configuration");
    if (!query.package.empty() && query.package != package)
        return std::unexpected(query_error("package-not-found", "Package not found: " + query.package));
    if(!query.configuration.empty() && manifest.contains("configurations") &&
       manifest.at("configurations").is_array() && !manifest.at("configurations").empty() &&
       std::find(manifest.at("configurations").begin(),manifest.at("configurations").end(),Json(query.configuration))==manifest.at("configurations").end())
        return std::unexpected(query_error("configuration-not-found","Configuration not found: "+query.configuration));

    std::vector<Entry> entries;
    auto read_entries = [&](const char* key, bool borrowed) -> Result<void> {
        if (!manifest.contains(key)) return {};
        if (!manifest.at(key).is_array())
            return std::unexpected(query_error("invalid-install-manifest", string(key) + " must be an array."));
        for (const auto& item : manifest.at(key)) {
            Json record = item;
            if (borrowed && item.is_string()) record = Json{{"path", item}};
            if (!record.is_object())
                return std::unexpected(query_error("invalid-install-manifest", "File entries must be objects."));
            for (const auto* name : {"component", "configuration", "destination", "path", "kind"})
                if (!valid_string_field(record, name))
                    return std::unexpected(query_error("invalid-install-manifest", "Invalid file entry field."));
            auto path = field(record, "destination", field(record, "path"));
            if (path.empty())
                return std::unexpected(query_error("invalid-install-manifest", "File entry has no destination or path."));
            Strings owners;
            const auto primary=field(record,"component");
            if(!primary.empty()) owners.push_back(primary);
            if(record.contains("components")) {
                if(!record.at("components").is_array())
                    return std::unexpected(query_error("invalid-install-manifest","Shared file components must be a string array."));
                for(const auto& owner:record.at("components")) {
                    if(!owner.is_string() || owner.get_ref<const string&>().empty())
                        return std::unexpected(query_error("invalid-install-manifest","Shared file component identities must be nonempty strings."));
                    const auto name=owner.get<string>();
                    if(std::find(owners.begin(),owners.end(),name)==owners.end()) owners.push_back(name);
                }
            }
            entries.push_back({primary, std::move(owners), field(record, "configuration", configuration),
                               std::move(path), field(record, "kind"), borrowed, std::move(record)});
        }
        return {};
    };
    if (auto result = read_entries("files", false); !result) return std::unexpected(result.error());
    if (auto result = read_entries("documents", false); !result) return std::unexpected(result.error());
    if (auto result = read_entries("runtimeReferences", true); !result) return std::unexpected(result.error());

    bool component_found = query.component.empty();
    bool configuration_found = query.configuration.empty() || configuration == query.configuration;
    if(manifest.contains("configurations") && manifest.at("configurations").is_array())
        for(const auto& value:manifest.at("configurations"))
            if(value.is_string() && value==query.configuration) configuration_found=true;
    // A declared component can have no files. Preserve such identities when
    // the manifest includes a components array or an object keyed by name.
    if (manifest.contains("components")) {
        const auto& components = manifest.at("components");
        if (!components.is_array() && !components.is_object())
            return std::unexpected(query_error("invalid-install-manifest", "components must be an array or object."));
        auto inspect = [&](const string& name, const Json& value) {
            const auto config = field(value, "configuration", configuration);
            if (query.configuration.empty() ||
                (config.empty() && !value.contains("configurations")) || config == query.configuration ||
                (value.contains("configurations") && value.at("configurations").is_object() &&
                 value.at("configurations").contains(query.configuration))) {
                configuration_found = true;
                if (name == query.component) component_found = true;
            }
        };
        if (components.is_object()) {
            for (auto it = components.begin(); it != components.end(); ++it) inspect(it.key(), it.value());
        } else {
            for (const auto& value : components) {
                if (value.is_string()) inspect(value.get<string>(), Json::object());
                else if (value.is_object() && value.contains("name") && value.at("name").is_string())
                    inspect(field(value, "name"), value);
                else return std::unexpected(query_error("invalid-install-manifest", "Invalid component identity."));
            }
        }
    }
    for (const auto& entry : entries) {
        if (query.configuration.empty() || entry.configuration.empty() || entry.configuration == query.configuration) {
            configuration_found = true;
            if (std::find(entry.components.begin(),entry.components.end(),query.component)!=entry.components.end()) component_found = true;
        }
    }
    if (!configuration_found)
        return std::unexpected(query_error("configuration-not-found", "Configuration not found: " + query.configuration));
    if (!component_found)
        return std::unexpected(query_error("component-not-found", "Component not found: " + query.component));

    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return std::tie(a.configuration, a.component, a.borrowed, a.kind, a.path) <
               std::tie(b.configuration, b.component, b.borrowed, b.kind, b.path);
    });
    Json files = Json::array(), references = Json::array();
    for (const auto& entry : entries) {
        if (!query.component.empty() &&
            std::find(entry.components.begin(),entry.components.end(),query.component)==entry.components.end()) continue;
        if (!query.configuration.empty() && !entry.configuration.empty() && entry.configuration != query.configuration) continue;
        (entry.borrowed ? references : files).push_back(entry.original);
    }
    return Json{{"package", package}, {"version", field(manifest, "version")},
                {"configuration", query.configuration.empty() ? configuration : query.configuration},
                {"component", query.component}, {"files", std::move(files)},
                {"runtimeReferences", std::move(references)}};
}

Result<Json> installed_component_query(const Path& prefix, const Path& manifest_path,
                                      const InstalledComponentQuery& query) {
    if (prefix.empty() || !relative_manifest_path(manifest_path))
        return std::unexpected(query_error("invalid-manifest-path",
            "An explicit prefix and a portable prefix-relative manifest file without dot components are required.", manifest_path));
    if (auto checked = ordinary_manifest_path(prefix, manifest_path); !checked)
        return std::unexpected(checked.error());
    const auto source = prefix / manifest_path;
    string bytes;
    JsonBytesWork work;
    const auto status=read_json_file_bytes(source,Limits{}.max_bytes,bytes,work);
    if(status!=JsonBytesStatus::ok)
        return std::unexpected(query_error("manifest-read-failed",
            status==JsonBytesStatus::too_large ? "Installation manifest exceeds byte limit." : "Cannot read installation manifest.", source));
    try {
        auto manifest=Json::parse(bytes);
        auto result = installed_component_query(manifest, query);
        if (!result) result.error().source = source;
        return result;
    } catch (const Json::exception& error) {
        return std::unexpected(query_error("invalid-install-manifest", error.what(), source));
    }
}

} // namespace cx::cps
