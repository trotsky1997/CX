// SPDX-License-Identifier: Apache-2.0
#include "cps_installed_resource_query.hpp"

#include <algorithm>
#include <tuple>
#include <vector>

namespace cx::cps {
namespace {

Error invalid_manifest(const string& message) {
    return {"invalid-install-manifest", message, {}};
}

string string_field(const Json& object, const char* key, const string& fallback = {}) {
    if (!object.contains(key)) return fallback;
    return object.at(key).get<string>();
}

bool valid_string_field(const Json& object, const char* key) {
    return !object.contains(key) || object.at(key).is_string();
}

bool relative_path(const string& path) {
    if (path.empty() || path.front() == '/' || path.front() == '\\' ||
        path.find('\0') != string::npos) return false;
    if (path.size() >= 2 && path[1] == ':') return false;
    std::size_t start = 0;
    bool has_name = false;
    while (start < path.size()) {
        const auto end = path.find_first_of("/\\", start);
        const auto part = path.substr(start, end == string::npos ? string::npos : end - start);
        if (part == "..") return false;
        if (!part.empty() && part != ".") has_name = true;
        if (end == string::npos) break;
        start = end + 1;
    }
    return has_name;
}

Result<std::vector<string>> owners(const Json& record, const char* singular,
                                  const char* plural) {
    std::vector<string> result;
    if (!valid_string_field(record, singular))
        return std::unexpected(invalid_manifest("Invalid resource owner field."));
    auto add = [&](const string& name) {
        if (!name.empty() && std::find(result.begin(), result.end(), name) == result.end())
            result.push_back(name);
    };
    add(string_field(record, singular));
    if (record.contains(plural)) {
        const auto& values = record.at(plural);
        if (!values.is_array())
            return std::unexpected(invalid_manifest("Resource owners must be an array."));
        for (const auto& value : values) {
            if (!value.is_string() || value.get<string>().empty())
                return std::unexpected(invalid_manifest("Resource owner names must be nonempty strings."));
            add(value.get<string>());
        }
    }
    return result;
}

bool matches(const string& filter, const std::vector<string>& values) {
    return filter.empty() || std::find(values.begin(), values.end(), filter) != values.end();
}

struct Resource {
    string path;
    string kind;
    string configuration;
    std::vector<string> components;
    std::vector<string> targets;
    Json record;
};

} // namespace

Result<Json> installed_resource_query(const Json& manifest, const InstalledResourceQuery& query) {
    if (!manifest.is_object() || !manifest.contains("package") ||
        !manifest.at("package").is_string() || manifest.at("package").get<string>().empty() ||
        !manifest.contains("files") || !manifest.at("files").is_array())
        return std::unexpected(invalid_manifest("The manifest must contain a package name and a files array."));
    if (!valid_string_field(manifest, "configuration"))
        return std::unexpected(invalid_manifest("Invalid manifest configuration."));

    const auto package = string_field(manifest, "package");
    if (!query.package.empty() && query.package != package)
        return std::unexpected(Error{"package-not-found", "Package not found: " + query.package, {}});

    const auto configuration = string_field(manifest, "configuration");
    std::vector<Resource> resources;
    for (const auto& record : manifest.at("files")) {
        if (!record.is_object())
            return std::unexpected(invalid_manifest("Resource entries must be objects."));
        for (const auto* key : {"destination", "path", "kind", "configuration", "package"})
            if (!valid_string_field(record, key))
                return std::unexpected(invalid_manifest("Invalid resource field."));
        const auto path = string_field(record, "destination", string_field(record, "path"));
        if (!relative_path(path))
            return std::unexpected(invalid_manifest("Resource paths must be prefix-relative without parent traversal."));
        auto components = owners(record, "component", "components");
        if (!components) return std::unexpected(components.error());
        auto targets = owners(record, "target", "targets");
        if (!targets) return std::unexpected(targets.error());
        const auto record_package = string_field(record, "package", package);
        const auto kind = string_field(record, "kind");
        const auto config = string_field(record, "configuration", configuration);
        if (record_package != package || !matches(query.component, *components) ||
            !matches(query.target, *targets) ||
            (!query.configuration.empty() && query.configuration != config) ||
            (!query.kind.empty() && query.kind != kind)) continue;
        resources.push_back({path, kind, config, std::move(*components), std::move(*targets), record});
    }
    std::stable_sort(resources.begin(), resources.end(), [](const Resource& a, const Resource& b) {
        return std::tie(a.path, a.kind, a.configuration, a.components, a.targets) <
               std::tie(b.path, b.kind, b.configuration, b.components, b.targets);
    });
    Json files = Json::array();
    for (const auto& resource : resources) {
        auto record = resource.record;
        record["path"] = resource.path;
        files.push_back(std::move(record));
    }
    return Json{{"package", package}, {"status", resources.empty() ? "missing" : "found"},
                {"files", std::move(files)}};
}

} // namespace cx::cps
