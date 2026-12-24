// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"
#include "choco_xml.hpp"
#include <algorithm>
#include <cctype>
#include <set>

namespace cx::upstream_native {
namespace {
using Index = std::map<string, Json>;
using winfeed::Element;
using winfeed::ChocoXml;

string lower_ascii(string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

string trim_copy(string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

bool truthy(const string &value) {
    auto v = lower_ascii(trim_copy(value));
    return v == "true" || v == "1";
}

Json dependencies_from_spec(const string &spec, const string &source,
                            CollectionBuilder &builder) {
    Json result = Json::array();
    for (std::size_t start = 0; start < spec.size();) {
        const auto end = spec.find('|', start);
        auto item = trim_copy(spec.substr(start, end == string::npos ? end : end - start));
        if (!item.empty()) {
            const auto colon = item.find(':');
            const auto next = colon == string::npos ? colon : item.find(':', colon + 1);
            auto name = trim_copy(item.substr(0, colon));
            if (name.empty()) {
                builder.issue(source, "invalid_dependency", "Chocolatey dependency has an empty package id");
            } else {
                Json edge = {{"name", name}, {"role", "runtime"}};
                if (colon != string::npos) {
                    auto requirement = trim_copy(item.substr(colon + 1,
                        next == string::npos ? next : next - colon - 1));
                    if (!requirement.empty()) edge["version"] = requirement;
                }
                if (next != string::npos) {
                    auto framework = trim_copy(item.substr(next + 1));
                    if (!framework.empty()) edge["framework"] = framework;
                }
                result.push_back(std::move(edge));
            }
        }
        if (end == string::npos) break;
        start = end + 1;
    }
    return result;
}

Json nuspec_dependencies(const Element &metadata, const string &source,
                        CollectionBuilder &builder) {
    Json result = Json::array();
    const auto &container = metadata.child("dependencies");
    auto add = [&](const Element &dependency, const string &framework) {
        auto name = trim_copy(dependency.attr("id"));
        if (name.empty()) {
            builder.issue(source, "invalid_dependency", "nuspec dependency has no id");
            return;
        }
        Json edge = {{"name", name}, {"role", "runtime"}};
        auto requirement = trim_copy(dependency.attr("version"));
        if (!requirement.empty()) edge["version"] = requirement;
        if (!framework.empty()) edge["framework"] = framework;
        result.push_back(std::move(edge));
    };
    for (const auto &part : container.children) {
        if (part.name == "dependency") add(part, "");
        if (part.name == "group")
            for (const auto &child : part.children)
                if (child.name == "dependency") add(child, part.attr("targetFramework"));
    }
    return result;
}

void emit(CollectionBuilder &builder, Index &index, const string &source,
          string id, string version, Json dependencies, Json metadata,
          Json revision, bool listed) {
    id = trim_copy(std::move(id));
    version = trim_copy(std::move(version));
    if (id.empty() || version.empty()) {
        builder.issue(source, "invalid_identity", "Chocolatey registration lacks package id or version");
        return;
    }
    const auto key = lower_ascii(id) + "\n" + version;
    if (!index.emplace(key, Json{{"id", id}, {"version", version},
                                 {"dependencies", std::move(dependencies)},
                                 {"metadata", std::move(metadata)},
                                 {"revision", std::move(revision)},
                                 {"listed", listed}, {"source", source}}).second) {
        builder.issue(source, "duplicate_release", "duplicate Chocolatey package identity " + id + "@" + version);
    }
}

void parse_nuspec(CollectionBuilder &builder, Index &index, const string &path,
                  const string &contents) {
    try {
        auto document = ChocoXml(contents).read();
        if (document.name != "package") {
            builder.issue(path, "invalid_nuspec", "expected a nuspec package document");
            return;
        }
        const auto &metadata = document.child("metadata");
        auto id = metadata.value("id");
        auto version = metadata.value("version");
        Json fields = Json::object();
        for (const auto *field : {"title", "authors", "owners", "description", "summary",
                                  "projectUrl", "licenseUrl", "copyright", "tags"}) {
            auto value = trim_copy(metadata.value(field));
            if (!value.empty()) fields[field] = value;
        }
        const bool listed = !metadata.value("listed").size() || truthy(metadata.value("listed"));
        Json revision = {{"format", "nuspec"}, {"source", path}};
        if (!metadata.value("releaseNotes").empty())
            revision["releaseNotes"] = metadata.value("releaseNotes");
        emit(builder, index, path, std::move(id), std::move(version),
             nuspec_dependencies(metadata, path, builder), std::move(fields),
             std::move(revision), listed);
    } catch (const std::exception &error) {
        builder.issue(path, "invalid_nuspec", error.what());
    }
}

string value_or(const Json &object, const char *key, const char *fallback = "") {
    if (!object.is_object() || !object.contains(key) || object.at(key).is_null()) return fallback;
    if (object.at(key).is_string()) return object.at(key).get<string>();
    return object.at(key).dump();
}

void parse_json_page(CollectionBuilder &builder, Index &index, const string &path,
                     const Json &page) {
    Json versions;
    if (page.is_array()) versions = page;
    else if (page.is_object() && page.contains("versions")) versions = page.at("versions");
    else if (page.is_object() && page.contains("data") && page.at("data").is_array()) versions = page.at("data");
    else if (page.is_object() && page.contains("items") && page.at("items").is_array()) versions = page.at("items");
    else {
        builder.issue(path, "invalid_registration", "expected a flat version array or registration page with versions");
        return;
    }
    if (!versions.is_array()) {
        builder.issue(path, "invalid_registration", "registration versions must be an array");
        return;
    }
    auto package_id = value_or(page, "id", value_or(page, "packageId").c_str());
    std::size_t ordinal = 0;
    for (const auto &entry : versions) {
        ++ordinal;
        if (!entry.is_object()) {
            builder.issue(path, "invalid_version", "version entry must be an object");
            continue;
        }
        const auto id = value_or(entry, "id", value_or(entry, "packageId", package_id.c_str()).c_str());
        const auto version = value_or(entry, "version", value_or(entry, "normalizedVersion").c_str());
        auto deps = entry.value("dependencies", Json::array());
        if (!deps.is_array()) deps = Json::array();
        Json normalized_deps = Json::array();
        for (const auto &dep : deps) {
            if (dep.is_string()) {
                normalized_deps.push_back({{"name", dep.get<string>()}, {"role", "runtime"}});
            } else if (dep.is_object()) {
                Json edge = {{"role", "runtime"}};
                auto name = value_or(dep, "id", value_or(dep, "packageId", value_or(dep, "name").c_str()).c_str());
                if (!name.empty()) edge["name"] = name;
                auto requirement = value_or(dep, "range", value_or(dep, "version").c_str());
                if (!requirement.empty()) edge["version"] = requirement;
                auto framework = value_or(dep, "targetFramework");
                if (!framework.empty()) edge["framework"] = framework;
                if (edge.contains("name")) normalized_deps.push_back(std::move(edge));
                else builder.issue(path, "invalid_dependency", "registration dependency lacks package id");
            }
        }
        Json metadata = Json::object();
        for (const auto *field : {"description", "summary", "authors", "owners", "projectUrl",
                                  "licenseUrl", "tags", "packageContent", "catalogEntry"})
            if (entry.contains(field)) metadata[field] = entry.at(field);
        bool listed = !entry.contains("listed") || entry.at("listed") != false;
        Json revision = {{"format", "registration-json"}, {"source", path}, {"ordinal", ordinal}};
        for (const auto *field : {"commitId", "revision", "catalogEntry", "packageHash", "packageHashAlgorithm"})
            if (entry.contains(field)) revision[field] = entry.at(field);
        emit(builder, index, path, id, version, std::move(normalized_deps),
             std::move(metadata), std::move(revision), listed);
    }
}

// Resolve only relative logical paths. No filesystem or network access is used.
// Reject paths that escape the snapshot's logical root.
string continuation_path(const string &path, const string &next) {
    if (next.empty() || next.front() == '/' || next.front() == '\\' ||
        next.find_first_of(":\\?#") != string::npos) return {};
    const auto slash = path.rfind('/');
    const auto combined = (slash == string::npos ? string{} : path.substr(0, slash + 1)) + next;
    std::vector<string> parts;
    for (std::size_t start = 0; start < combined.size();) {
        const auto end = combined.find('/', start);
        auto part = combined.substr(start, end == string::npos ? end : end - start);
        if (part == "..") {
            if (parts.empty()) return {};
            parts.pop_back();
        } else if (!part.empty() && part != ".") {
            parts.push_back(std::move(part));
        }
        if (end == string::npos) break;
        start = end + 1;
    }
    string result;
    for (const auto &part : parts) {
        if (!result.empty()) result += '/';
        result += part;
    }
    return result;
}

// Track both visited pages and the current traversal chain. A shared page is
// emitted once, while a back edge explicitly marks coverage as partial.
void collect_pages(CollectionBuilder &builder, Index &index) {
    const auto &documents = builder.input().documents;
    std::set<string> visited, active;
    struct Frame {
        string path;
        std::vector<string> next;
        std::size_t position = 0;
    };
    std::vector<Frame> stack;
    auto enter = [&](const string &path) {
        visited.insert(path);
        active.insert(path);
        Frame frame{path, {}, 0};
        try {
            auto page = Json::parse(documents.at(path));
            parse_json_page(builder, index, path, page);
            if (page.is_object()) {
                for (const auto *field : {"@next", "next", "nextPage", "nextUrl", "continuation"}) {
                    if (page.contains(field) && page.at(field).is_string()) {
                        auto next = page.at(field).get<string>();
                        if (!next.empty()) frame.next.push_back(std::move(next));
                    }
                }
            }
        } catch (const std::exception &error) {
            builder.issue(path, "invalid_registration", error.what());
        }
        stack.push_back(std::move(frame));
    };
    for (const auto &[path, contents] : documents) {
        const auto suffix = lower_ascii(path);
        if (suffix.ends_with(".nuspec")) {
            parse_nuspec(builder, index, path, contents);
            continue;
        }
        if (!suffix.ends_with(".json") || visited.contains(path)) continue;
        enter(path);
        while (!stack.empty()) {
            auto &frame = stack.back();
            if (frame.position == frame.next.size()) {
                active.erase(frame.path);
                stack.pop_back();
                continue;
            }
            const auto next = frame.next[frame.position++];
            const auto target = continuation_path(frame.path, next);
            if (target.empty() || !documents.contains(target)) {
                builder.issue(frame.path, "uncovered_pagination",
                              "registration advertises an external or unsupplied next page: " + next);
            } else if (active.contains(target)) {
                builder.issue(frame.path, "pagination_cycle", "registration continuation cycle: " + next);
            } else if (!visited.contains(target)) {
                enter(target);
            }
        }
    }
}
} // namespace

CollectionResult collect_chocolatey(const CollectionInput &input, const Bounds &bounds) {
    CollectionBuilder builder(input, "chocolatey", bounds);
    Index releases;
    collect_pages(builder, releases);
    for (const auto &[key, item] : releases) {
        (void)key;
        const auto &metadata = item.at("metadata");
        const auto id = item.at("id").get<string>();
        const auto version = item.at("version").get<string>();
        const auto native_id = "chocolatey:" + lower_ascii(id) + "@" + version;
        Json variant = {{"listed", item.at("listed")}, {"format", item.at("revision").value("format", "")}};
        Json revision = item.at("revision");
        if (revision.contains("ordinal")) variant["registrationOrdinal"] = revision.at("ordinal");
        builder.add(id, version, native_id, std::move(revision), std::move(variant),
                    item.at("dependencies"), metadata, item.at("source").get<string>());
    }
    return builder.finish("explicit-snapshot", false);
}
} // namespace cx::upstream_native
