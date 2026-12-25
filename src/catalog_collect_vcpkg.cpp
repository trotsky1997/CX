// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"
#include "catalog_vcpkg_version_rules.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace cx::upstream_native {
namespace {

bool starts_with(const string& value, const string& prefix) {
    return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

bool ends_with(const string& value, const string& suffix) {
    return value.size() >= suffix.size() &&
           value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

string path_port_name(const string& path) {
    const string prefix = "ports/";
    const string suffix = "/vcpkg.json";
    if (!starts_with(path, prefix) || !ends_with(path, suffix) ||
        path.size() < prefix.size() + suffix.size()) return {};
    const auto name = path.substr(prefix.size(), path.size() - prefix.size() - suffix.size());
    if (name.empty() || name.find('/') != string::npos) return {};
    return name;
}

string version_file_name(const string& path) {
    const string prefix = "versions/";
    if (!starts_with(path, prefix) || !ends_with(path, ".json")) return {};
    const string rest = path.substr(prefix.size());
    const auto slash = rest.find('/');
    if (slash == string::npos || slash == 0 || slash + 1 >= rest.size()) return {};
    const string filename = rest.substr(slash + 1);
    if (filename.find('/') != string::npos || filename.size() <= 5) return {};
    const string name = filename.substr(0, filename.size() - 5);
    if (name.empty()) return {};
    return name;
}

string field_string(const Json& object, const char* key) {
    if (!object.is_object()) return {};
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<string>() : string{};
}

string version_value(const Json& value) {
    VcpkgVersion normalized;
    return normalize_vcpkg_version(value, normalized) ? normalized.value : string{};
}

// Registry paths are rooted at $/. Resolve only against supplied logical
// documents, without filesystem access or normalization of traversal segments.
string local_manifest_path(const string& registry_path) {
    if (!starts_with(registry_path, "$/") || registry_path.size() <= 2) return {};
    const string relative = registry_path.substr(2);
    if (relative.find('\\') != string::npos || relative.find(':') != string::npos ||
        relative.find('\0') != string::npos) return {};
    std::size_t begin = 0;
    while (begin < relative.size()) {
        const auto end = relative.find('/', begin);
        const auto segment = relative.substr(begin, end == string::npos ? string::npos : end - begin);
        if (segment.empty() || segment == "." || segment == "..") return {};
        if (end == string::npos) break;
        begin = end + 1;
        if (begin == relative.size()) return {};
    }
    return relative + "/vcpkg.json";
}

Json manifest_dependencies(const Json& manifest, CollectionBuilder& builder,
                           const string& path) {
    Json dependencies = Json::array();
    const auto append = [&](const Json& items, const string& role) {
        if (!items.is_array()) return;
        for (const auto& item : items) {
            Json dependency = Json::object();
            dependency["requirement"] = "";
            if (item.is_string()) {
                dependency["name"] = item.get<string>();
            } else if (item.is_object()) {
                const string name = field_string(item, "name");
                if (name.empty()) continue;
                dependency["name"] = name;
                for (const char* key : {"features", "platform"}) {
                    const auto it = item.find(key);
                    if (it != item.end()) dependency[key] = *it;
                }
                const auto host = item.find("host");
                if (host != item.end()) {
                    if (host->is_boolean()) dependency["host"] = *host;
                    else builder.issue(path, "invalid-dependency", "vcpkg dependency host must be boolean");
                }
                const auto minimum = item.find("version>=");
                if (minimum != item.end()) {
                    const string value = field_string(item, "version>=");
                    if (value.find_first_not_of(" \t\r\n") == string::npos) {
                        builder.issue(path, "invalid-dependency", "vcpkg dependency version>= must be a nonempty string");
                    } else {
                        dependency["version>="] = value;
                        dependency["requirement"] = ">=" + value;
                    }
                }
                const auto defaults = item.find("default-features");
                if (defaults != item.end()) dependency["default-features"] = *defaults;
            } else {
                continue;
            }
            dependency["role"] = role;
            dependencies.push_back(std::move(dependency));
        }
    };
    if (!manifest.is_object()) return dependencies;
    const auto deps = manifest.find("dependencies");
    if (deps != manifest.end() && deps->is_array()) append(*deps, "runtime");
    const auto features = manifest.find("features");
    if (features != manifest.end() && features->is_object()) {
        for (auto it = features->begin(); it != features->end(); ++it) {
            if (!it.value().is_object()) continue;
            const auto feature_deps = it.value().find("dependencies");
            if (feature_deps != it.value().end() && feature_deps->is_array())
                append(*feature_deps, "feature:" + it.key());
        }
    }
    return dependencies;
}

Json manifest_metadata(const Json& manifest) {
    Json metadata = Json::object();
    if (!manifest.is_object()) return metadata;
    for (const char* key : {"description", "supports", "license", "homepage", "documentation",
                            "features", "builtin-baseline"}) {
        const auto it = manifest.find(key);
        if (it != manifest.end()) metadata[key] = *it;
    }
    return metadata;
}

Json port_version(const Json& entry) {
    const auto it = entry.find("port-version");
    if (it != entry.end() && it->is_number_integer()) return *it;
    return 0;
}

} // namespace

CollectionResult collect_vcpkg(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "vcpkg", bounds);
    bool saw_history = false;
    std::vector<string> paths;
    paths.reserve(input.documents.size());
    for (const auto& document : input.documents) paths.push_back(document.first);
    std::sort(paths.begin(), paths.end());

    for (const auto& path : paths) {
        const string name = version_file_name(path);
        if (name.empty()) continue;
        saw_history = true;
        const Json document = builder.json_document(path);
        if (!document.is_object()) {
            builder.issue(path, "invalid-document", "vcpkg versions document must be a JSON object");
            continue;
        }
        const auto entries = document.find("versions");
        if (entries == document.end() || !entries->is_array()) {
            builder.issue(path, "invalid-versions", "vcpkg versions document has no versions array");
            continue;
        }
        for (const auto& entry : *entries) {
            if (!entry.is_object()) {
                builder.issue(path, "invalid-version", "vcpkg version entry must be a JSON object");
                continue;
            }
            const string version = version_value(entry);
            const string tree = field_string(entry, "git-tree");
            const string registry_path = field_string(entry, "path");
            const bool has_tree = entry.contains("git-tree");
            const bool has_path = entry.contains("path");
            if (has_tree && has_path) {
                builder.issue(path, "unsupported-version", "vcpkg version entry declares both git-tree and path");
                continue;
            }
            if (version.empty() || (has_tree ? tree.empty() : registry_path.empty())) {
                builder.issue(path, "incomplete-version", "vcpkg version entry requires a version field and git-tree or path provenance");
                continue;
            }
            Json revision = vcpkg_revision(entry);
            const string native_id = path + "#" + version + "#" +
                                     std::to_string(port_version(entry).get<int>());
            Json metadata = Json::object();
            metadata["scope"] = "history";
            metadata["versionScheme"] = vcpkg_version_scheme(entry);
            Json dependencies = Json::array();
            if (has_path) {
                const string manifest_path = local_manifest_path(registry_path);
                if (manifest_path.empty()) {
                    builder.issue(path, "unsupported-version", "vcpkg path must be a registry-rooted logical directory");
                    continue;
                }
                revision["path"] = registry_path;
                metadata["path"] = registry_path;
                const Json manifest = builder.json_document(manifest_path);
                if (!manifest.is_object()) {
                    if (!manifest.is_null())
                        builder.issue(manifest_path, "invalid-manifest", "vcpkg port manifest must be a JSON object");
                } else {
                    const string declared_name = field_string(manifest, "name");
                    if (!declared_name.empty() && declared_name != name) {
                        builder.issue(manifest_path, "name-mismatch", "vcpkg manifest name does not match its versions file");
                    } else {
                        VcpkgVersion declared;
                        if (!normalize_vcpkg_version(manifest, declared) ||
                            declared.scheme != vcpkg_version_scheme(entry) ||
                            declared.value != version ||
                            declared.port_version != port_version(entry).get<int>()) {
                            builder.issue(manifest_path, "version-mismatch",
                                          "vcpkg manifest version identity does not match its versions entry");
                        } else {
                            metadata = manifest_metadata(manifest);
                            metadata["scope"] = "history";
                            metadata["versionScheme"] = vcpkg_version_scheme(entry);
                            metadata["path"] = registry_path;
                            dependencies = manifest_dependencies(manifest, builder, manifest_path);
                        }
                    }
                }
            }
            builder.add(name, version, native_id, std::move(revision), Json::object(),
                        std::move(dependencies), std::move(metadata), path);
        }
    }

    for (const auto& path : paths) {
        const string name = path_port_name(path);
        if (name.empty()) continue;
        const Json manifest = builder.json_document(path);
        if (!manifest.is_object()) {
            builder.issue(path, "invalid-manifest", "vcpkg port manifest must be a JSON object");
            continue;
        }
        const string declared_name = field_string(manifest, "name");
        if (!declared_name.empty() && declared_name != name) {
            builder.issue(path, "name-mismatch", "vcpkg manifest name does not match its ports path");
            continue;
        }
        string version = version_value(manifest);
        if (version.empty()) {
            builder.issue(path, "missing-version", "current vcpkg port manifest has no recognized version field");
            continue;
        }
        Json revision = vcpkg_revision(manifest);
        Json metadata = manifest_metadata(manifest);
        metadata["scope"] = "current";
        metadata["versionScheme"] = vcpkg_version_scheme(manifest);
        const string native_id = path + "#current#" + version + "#" +
                                 std::to_string(port_version(manifest).get<int>());
        builder.add(name, version, native_id, std::move(revision), Json::object(),
                    manifest_dependencies(manifest, builder, path), std::move(metadata), path);
    }
    return builder.finish(saw_history ? "current-and-history" : "current", saw_history);
}

} // namespace cx::upstream_native
