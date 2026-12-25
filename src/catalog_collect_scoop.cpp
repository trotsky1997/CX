// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace cx::upstream_native {
namespace {
bool component(std::string_view value) {
    if (value.empty() || value == "." || value == "..") return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '+';
    });
}

bool supported_architecture(const string& arch) {
    return arch == "32bit" || arch == "64bit" || arch == "arm64";
}

void append_edge(CollectionBuilder& builder, const string& path, Json& result,
                 const Json& item, const char* role, const string& group = {}) {
    if (!item.is_string()) {
        builder.issue(path, "invalid_dependency", "Scoop dependency must be a package name string");
        return;
    }
    const string spec = item.get<string>();
    const auto slash = spec.find('/');
    const string name = spec.substr(slash == string::npos ? 0 : slash + 1);
    if (!component(name)) {
        builder.issue(path, "invalid_dependency", "Scoop dependency has an invalid package name");
        return;
    }
    Json edge = {{"name", name}, {"requirement", ""}, {"role", role}};
    if (slash != string::npos) {
        const string bucket = spec.substr(0, slash);
        if (!component(bucket)) {
            builder.issue(path, "invalid_dependency", "Scoop dependency has an invalid bucket name");
            return;
        }
        edge["bucket"] = bucket;
    }
    if (!group.empty()) edge["suggestion"] = group;
    result.push_back(std::move(edge));
}

Json dependencies(CollectionBuilder& builder, const string& path, const Json& manifest) {
    Json result = Json::array();
    const auto depends = manifest.find("depends");
    if (depends != manifest.end()) {
        if (depends->is_array()) {
            for (const auto& item : *depends) append_edge(builder, path, result, item, "runtime");
        } else {
            append_edge(builder, path, result, *depends, "runtime");
        }
    }
    const auto suggest = manifest.find("suggest");
    if (suggest != manifest.end()) {
        if (suggest->is_object()) {
            for (auto it = suggest->begin(); it != suggest->end(); ++it) {
                if (it.value().is_array()) {
                    for (const auto& item : it.value())
                        append_edge(builder, path, result, item, "suggest", it.key());
                } else {
                    append_edge(builder, path, result, it.value(), "suggest", it.key());
                }
            }
        } else if (suggest->is_array()) {
            for (const auto& item : *suggest) append_edge(builder, path, result, item, "suggest");
        } else {
            append_edge(builder, path, result, *suggest, "suggest");
        }
    }
    return result;
}

void emit_manifest(CollectionBuilder& builder, const string& path, const string& name,
                   const Json& manifest, bool historical) {
    if (!manifest.is_object() || !manifest.contains("version") ||
        !manifest.at("version").is_string() || manifest.at("version").get<string>().empty()) {
        builder.issue(path, "invalid_manifest", "Scoop manifest must contain a non-empty string version");
        return;
    }
    const string version = manifest.at("version").get<string>();
    const string base_id = "scoop:" + name + (historical ? ":version:" + version : "");
    const auto architectures = manifest.find("architecture");
    if (architectures != manifest.end() && !architectures->is_object()) {
        builder.issue(path, "invalid_architecture", "Scoop architecture must be an object");
        return;
    }
    auto emit = [&](Json effective, const string& arch) {
        Json variant = Json::object();
        string native_id = base_id;
        if (!arch.empty()) {
            variant["architecture"] = arch;
            native_id += ":architecture:" + arch;
        }
        Json metadata = {{"scoop", effective}, {"historical", historical}};
        if (effective.contains("url")) metadata["url"] = effective.at("url");
        builder.add(name, version, native_id, Json{{"version", version}},
                    std::move(variant), dependencies(builder, path, effective), std::move(metadata), path);
    };
    if (architectures == manifest.end() || architectures->empty()) {
        emit(manifest, {});
        return;
    }
    for (auto it = architectures->begin(); it != architectures->end(); ++it) {
        const string arch = it.key();
        if (!supported_architecture(arch)) {
            builder.issue(path, "unsupported_architecture", "Unsupported Scoop architecture: " + arch);
            continue;
        }
        if (!it.value().is_object() || it.value().contains("architecture") ||
            (it.value().contains("version") && it.value().at("version") != manifest.at("version"))) {
            builder.issue(path, "invalid_architecture", "Invalid Scoop architecture override: " + arch);
            continue;
        }
        Json effective = manifest;
        effective.erase("architecture");
        effective.update(it.value());
        emit(std::move(effective), arch);
    }
}
} // namespace

CollectionResult collect_scoop(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "scoop", bounds);
    std::vector<string> current;
    std::vector<string> history;
    for (const auto& [path, _] : input.documents) {
        if (path.starts_with("bucket/") && path.ends_with(".json") && path != "bucket/index.json")
            current.push_back(path);
        else if (path.starts_with("history/") && path.find("/bucket/") != string::npos &&
                 path.ends_with(".json"))
            history.push_back(path);
    }
    std::sort(current.begin(), current.end());
    std::sort(history.begin(), history.end());
    for (const auto& path : current) {
        const string name = path.substr(7, path.size() - 12);
        if (!component(name)) continue;
        Json manifest = builder.json_document(path);
        if (!manifest.is_null()) emit_manifest(builder, path, name, manifest, false);
    }
    for (const auto& path : history) {
        const auto bucket = path.find("/bucket/");
        constexpr std::size_t version_begin = 8;
        if (bucket == string::npos || bucket <= version_begin) continue;
        const string version = path.substr(version_begin, bucket - version_begin);
        const string name = path.substr(bucket + 8, path.size() - (bucket + 8) - 5);
        if (!component(version) || !component(name)) continue;
        Json manifest = builder.json_document(path);
        if (manifest.is_null()) continue;
        if (manifest.is_object() && !manifest.contains("version")) manifest["version"] = version;
        if (manifest.is_object() && manifest.contains("version") &&
            manifest.at("version").is_string() && manifest.at("version") != version) {
            builder.issue(path, "version_mismatch", "Scoop history path and manifest versions differ");
            continue;
        }
        emit_manifest(builder, path, name, manifest, true);
    }
    return builder.finish("explicit Scoop bucket manifests", !history.empty());
}

} // namespace cx::upstream_native
