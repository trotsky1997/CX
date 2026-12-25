// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <utility>

namespace cx::upstream_native {
namespace {

bool has(const Json& value, const char* key) {
    return value.is_object() && value.contains(key) && !value[key].is_null();
}

string scalar_text(const Json& value) {
    if (value.is_string()) return value.get<string>();
    if (value.is_number() || value.is_boolean()) return value.dump();
    return {};
}

string text_at(const Json& value, const char* key) {
    return has(value, key) ? scalar_text(value[key]) : string{};
}

string filename_stem(const string& path) {
    const auto slash = path.find_last_of("/\\");
    string name = slash == string::npos ? path : path.substr(slash + 1);
    const auto dot = name.find_last_of('.');
    if (dot != string::npos) name.resize(dot);
    return name;
}

bool index_path(const string& path) {
    const auto slash = path.find_last_of("/\\");
    const string leaf = slash == string::npos ? path : path.substr(slash + 1);
    return leaf == "index.json" || leaf == "cx-index.json";
}

Json without_keys(const Json& value, const std::set<string>& omitted) {
    Json result = Json::object();
    if (!value.is_object()) return result;
    for (auto it = value.begin(); it != value.end(); ++it)
        if (!omitted.count(it.key())) result[it.key()] = it.value();
    return result;
}

Json release_revision(const Json& row) {
    // Keep refs exactly as supplied. They are opaque provenance, not hashes to
    // verify or values to resolve.
    Json revision = Json::object();
    for (const char* key : {"revision", "commit", "ref", "tag", "branch"})
        if (has(row, key)) revision[key] = row[key];
    return revision;
}

Json dependencies_of(const Json& row) {
    Json dependencies = Json::array();
    if (!has(row, "dependencies")) return dependencies;
    const Json& source = row["dependencies"];
    if (source.is_array()) {
        for (const auto& dependency : source) {
            if (dependency.is_string()) {
                dependencies.push_back({{"name", dependency.get<string>()},
                                        {"requirement", ""}, {"role", "runtime"}});
            } else if (dependency.is_object()) {
                string name = text_at(dependency, "name");
                if (name.empty()) name = text_at(dependency, "package");
                if (!name.empty()) {
                    Json edge = dependency;
                    edge["name"] = name;
                    if (!has(edge, "requirement")) edge["requirement"] = text_at(dependency, "version");
                    if (text_at(edge, "role").empty()) edge["role"] = "runtime";
                    dependencies.push_back(std::move(edge));
                }
            }
        }
    } else if (source.is_object()) {
        for (auto it = source.begin(); it != source.end(); ++it) {
            Json edge = it.value().is_object() ? it.value() : Json::object();
            edge["name"] = it.key();
            if (!has(edge, "requirement"))
                edge["requirement"] = it.value().is_object() ? text_at(edge, "version") : scalar_text(it.value());
            if (text_at(edge, "role").empty()) edge["role"] = "runtime";
            dependencies.push_back(std::move(edge));
        }
    }
    return dependencies;
}

void emit_release(CollectionBuilder& builder, const string& package_name,
                  const string& package_path, const string& version,
                  const Json& release, const Json& package_defaults) {
    if (version.empty() || !release.is_object()) {
        builder.issue(package_path, "invalid-release", "Git registry release requires a version and JSON object.");
        return;
    }
    Json merged = package_defaults.is_object() ? package_defaults : Json::object();
    for (auto it = release.begin(); it != release.end(); ++it) merged[it.key()] = it.value();

    string native_id = text_at(merged, "id");
    if (native_id.empty()) native_id = package_name + "@" + version;
    Json metadata = without_keys(merged, {"name", "package", "version", "versions",
        "releases", "dependencies", "revision", "commit", "ref", "tag", "branch",
        "variants", "platforms", "yanked", "id"});
    if (has(merged, "yanked")) metadata["yanked"] = merged["yanked"];

    const Json dependencies = dependencies_of(merged);
    const Json revision = release_revision(merged);
    Json variants = Json::array();
    if (has(merged, "variants")) {
        const Json& value = merged["variants"];
        if (value.is_array()) variants = value;
        else if (value.is_object()) {
            for (auto it = value.begin(); it != value.end(); ++it) {
                Json variant = it.value();
                if (variant.is_object() && !variant.contains("platform"))
                    variant["platform"] = it.key();
                else if (!variant.is_object()) variant = Json{{"platform", it.key()}, {"value", variant}};
                variants.push_back(std::move(variant));
            }
        }
    } else if (has(merged, "platforms")) {
        const Json& value = merged["platforms"];
        if (value.is_array()) {
            for (const auto& platform : value)
                variants.push_back(Json{{"platform", platform}});
        } else if (value.is_object()) {
            for (auto it = value.begin(); it != value.end(); ++it) {
                Json variant = it.value();
                if (variant.is_object()) variant["platform"] = it.key();
                else variant = Json{{"platform", it.key()}, {"value", variant}};
                variants.push_back(std::move(variant));
            }
        }
    }
    if (variants.empty()) variants.push_back(Json::object());

    for (const auto& variant : variants) {
        const auto id = variant.empty() ? native_id : native_id + "#" + variant.dump();
        builder.add(package_name, version, id, revision, variant,
                    has(variant, "dependencies") ? dependencies_of(variant) : dependencies,
                    metadata, package_path);
    }
}

void collect_package(CollectionBuilder& builder, const string& path,
                     const string& fallback_name, const Json& package) {
    if (!package.is_object()) {
        builder.issue(path, "invalid-package", "Package document must contain a JSON object.");
        return;
    }
    string name = text_at(package, "name");
    if (name.empty()) name = text_at(package, "package");
    if (name.empty()) name = fallback_name;
    if (name.empty()) {
        builder.issue(path, "missing-name", "Package document has no package name.");
        return;
    }

    const Json defaults = without_keys(package, {"name", "package", "versions", "releases"});
    const Json* releases = nullptr;
    if (has(package, "releases")) releases = &package["releases"];
    else if (has(package, "versions")) releases = &package["versions"];

    const string current = text_at(package, "version");
    bool emitted_current = false;
    if (releases) {
        if (releases->is_object()) {
            for (auto it = releases->begin(); it != releases->end(); ++it) {
                emit_release(builder, name, path, it.key(), it.value(), defaults);
                if (it.key() == current && it.value().is_object()) emitted_current = true;
            }
        } else if (releases->is_array()) {
            for (const auto& release : *releases) {
                string version = text_at(release, "version");
                if (version.empty()) version = text_at(release, "tag");
                emit_release(builder, name, path, version, release, defaults);
                if (!version.empty() && version == current && release.is_object()) emitted_current = true;
            }
        } else {
            builder.issue(path, "invalid-releases", "Package releases must be an object or array.");
        }
    }

    // Some registries publish the current version directly on the package row.
    if (!current.empty() && !emitted_current) emit_release(builder, name, path, current, package, Json::object());
    if (!releases && current.empty())
        builder.issue(path, "missing-releases", "Git registry package has no release information.");
}

string resolve_document(const string& index, string reference) {
    std::replace(reference.begin(), reference.end(), '\\', '/');
    if (reference.empty() || reference.front() == '/' || reference.find(':') != string::npos ||
        reference.find('\0') != string::npos) return {};
    const auto relative = (cx::path(index).parent_path() / cx::path(reference)).lexically_normal();
    auto name = u8(relative);
    std::replace(name.begin(), name.end(), '\\', '/');
    if (name == ".." || name.starts_with("../") || !name.ends_with(".json") || index_path(name)) return {};
    return name;
}

} // namespace

CollectionResult collect_git(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "git", bounds);
    std::set<string> referenced;
    const auto collect_entry = [&](const string& path, const string& fallback, const Json& entry) {
        if (!entry.is_string() && !has(entry, "document")) {
            collect_package(builder, path, fallback, entry);
            return;
        }
        const auto& value = entry.is_string() ? entry : entry.at("document");
        const auto target = value.is_string() ? resolve_document(path, value.get<string>()) : string{};
        if (target.empty()) {
            builder.issue(value.is_string() ? value.get<string>() : path, "invalid-document-reference",
                          "Package document must be a relative JSON path inside the snapshot.");
            return;
        }
        if (!referenced.insert(target).second) return;
        const auto document = builder.json_document(target);
        if (document.is_null()) return;
        const auto alias = text_at(entry, "name");
        const auto name = alias.empty() ? fallback : alias;
        collect_package(builder, target, name.empty() ? filename_stem(target) : name, document);
    };

    // Explicit index documents take precedence. Other supplied JSON documents
    // are treated as per-package documents; no Git commands or network access
    // are involved in collection.
    for (const auto& [path, contents] : input.documents) {
        (void)contents;
        if (!index_path(path)) continue;
        const Json index = builder.json_document(path);
        if (!index.is_object()) {
            builder.issue(path, "invalid-index", "Git registry index must be a JSON object.");
            continue;
        }
        if (!has(index, "packages")) {
            builder.issue(path, "missing-packages", "Git registry index has no packages field.");
            continue;
        }
        const Json& packages = index["packages"];
        if (packages.is_object()) {
            for (auto it = packages.begin(); it != packages.end(); ++it)
                collect_entry(path, it.key(), it.value());
        } else if (packages.is_array()) {
            for (const auto& package : packages)
                collect_entry(path, {}, package);
        } else {
            builder.issue(path, "invalid-packages", "Index packages must be an object or array.");
        }
    }

    for (const auto& [path, contents] : input.documents) {
        (void)contents;
        if (index_path(path) || referenced.contains(path)) continue;
        if (resolve_document("index.json", path).empty()) {
            builder.issue(path, "invalid-document-path", "Package path must be inside the snapshot.");
            continue;
        }
        const Json document = builder.json_document(path);
        if (document.is_object()) collect_package(builder, path, filename_stem(path), document);
        else builder.issue(path, "invalid-package", "Per-package document must be a JSON object.");
    }

    if (input.documents.empty())
        builder.issue("", "missing-documents", "No explicit Git registry documents were supplied.");
    return builder.finish("all-supported-versions", true);
}

} // namespace cx::upstream_native
