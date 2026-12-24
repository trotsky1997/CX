// SPDX-License-Identifier: Apache-2.0
#include "catalog_scoop_arch_manifest.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace cx::upstream_native {
namespace {

const std::vector<string> architectures = {"32bit", "64bit", "arm64"};

string text_value(const Json& object, const char* key) {
    if (!object.is_object()) return {};
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<string>() : string{};
}

string normalize_relative_path(string path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    while (path.rfind("./", 0) == 0) path.erase(0, 2);
    return path;
}

string manifest_name(const string& path) {
    const string normalized = normalize_relative_path(path);
    const auto slash = normalized.find_last_of('/');
    string name = slash == string::npos ? normalized : normalized.substr(slash + 1);
    const auto dot = name.find_last_of('.');
    if (dot != string::npos) name.erase(dot);
    return name;
}

bool safe_bucket_path(const string& path) {
    if (path.empty() || path.front() == '/' || path.find(':') != string::npos) return false;
    std::size_t start = 0;
    while (start <= path.size()) {
        const auto end = path.find('/', start);
        const string part = path.substr(start, end == string::npos ? string::npos : end - start);
        if (part == ".." || part.empty()) return false;
        if (end == string::npos) break;
        start = end + 1;
    }
    return true;
}

string scalar_or_array_url(const Json& value) {
    if (value.is_string()) return value.get<string>();
    if (value.is_array()) {
        for (const auto& item : value)
            if (item.is_string() && !item.get<string>().empty()) return item.get<string>();
    }
    return {};
}

Json architecture_block(const Json& manifest, const string& arch) {
    const auto override_it = manifest.find("architecture");
    if (override_it != manifest.end() && override_it->is_object()) {
        const auto it = override_it->find(arch);
        if (it != override_it->end() && it->is_object()) return *it;
    }
    return Json::object();
}

string declared_url(const Json& manifest, const Json& override_block) {
    const string override_url = scalar_or_array_url(override_block.value("url", Json{}));
    if (!override_url.empty()) return override_url;
    return scalar_or_array_url(manifest.value("url", Json{}));
}

Json declared_hash(const Json& manifest, const Json& override_block) {
    const auto it = override_block.find("hash");
    if (it != override_block.end()) return *it;
    const auto base = manifest.find("hash");
    return base == manifest.end() ? Json{} : *base;
}

Json dependencies(const Json& manifest) {
    Json result = Json::array();
    const auto it = manifest.find("depends");
    if (it == manifest.end()) return result;
    if (it->is_string()) {
        result.push_back({{"name", it->get<string>()}, {"requirement", "*"}, {"role", "runtime"}});
    } else if (it->is_array()) {
        for (const auto& dependency : *it) {
            if (dependency.is_string() && !dependency.get<string>().empty())
                result.push_back({{"name", dependency.get<string>()}, {"requirement", "*"}, {"role", "runtime"}});
        }
    }
    return result;
}

Json source_material(const Json& manifest, const Json& override_block, const string& url,
                     const Json& hash) {
    Json material = {{"url", url}, {"declared_hash", hash}, {"downloaded", false},
                     {"executed", false}};
    for (const char* field : {"extract_dir", "extract_to", "installer", "innosetup", "pre_install",
                              "post_install", "pre_uninstall", "post_uninstall", "env_add_path",
                              "persist", "bin", "shortcuts"}) {
        const auto it = override_block.find(field);
        if (it != override_block.end()) material[field] = *it;
        else {
            const auto base = manifest.find(field);
            if (base != manifest.end()) material[field] = *base;
        }
    }
    return material;
}

} // namespace

CollectionResult collect_scoop_arch_manifest(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "scoop", bounds);
    for (const auto& entry : input.documents) {
        const string relative = normalize_relative_path(entry.first);
        if (!safe_bucket_path(relative) || relative.size() < 5 ||
            relative.substr(relative.size() - 5) != ".json") {
            builder.issue(entry.first, "invalid_manifest_path",
                          "Scoop manifests must use a safe bucket-relative .json path.");
            continue;
        }

        Json manifest = builder.json_document(entry.first);
        if (!manifest.is_object()) {
            builder.issue(entry.first, "invalid_manifest", "Scoop manifest must be a JSON object.");
            continue;
        }
        const string name = manifest_name(relative);
        const string version = text_value(manifest, "version");
        if (name.empty() || version.empty()) {
            builder.issue(entry.first, "missing_identity", "Scoop manifest requires a path-derived name and string version.");
            continue;
        }
        const string homepage = text_value(manifest, "homepage");
        bool emitted = false;
        const Json deps = dependencies(manifest);
        for (const auto& arch : architectures) {
            const Json block = architecture_block(manifest, arch);
            const string url = declared_url(manifest, block);
            if (url.empty()) continue;
            const Json hash = declared_hash(manifest, block);
            Json variant = {{"architecture", arch}, {"platform", "windows"}, {"availability", true}};
            Json metadata = {{"provider", "scoop"}, {"bucket_relative_name", relative},
                             {"homepage", homepage}, {"source_material", source_material(manifest, block, url, hash)}};
            builder.add(name, version, relative + "#" + arch,
                        {{"version", version}, {"url", url}, {"declared_hash", hash}},
                        std::move(variant), deps, std::move(metadata), entry.first);
            emitted = true;
        }
        if (!emitted)
            builder.issue(entry.first, "missing_url", "Scoop manifest declares no usable base or supported architecture URL.");
    }
    return builder.finish("scoop_bucket_snapshot", false);
}

} // namespace cx::upstream_native
