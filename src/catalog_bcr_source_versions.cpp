// SPDX-License-Identifier: Apache-2.0
#include "catalog_bcr_source_versions.hpp"

#include <set>

namespace cx::upstream_native {
namespace {

bool safe_component(const string& s) {
    if (s.empty() || s == "." || s == "..") return false;
    for (unsigned char c : s) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' || c == '+'))
            return false;
    }
    return true;
}

void issue(BcrSourceVersions& result, const string& path, const string& code,
           const string& message) {
    result.issues.push_back({{"path", path}, {"code", code}, {"message", message}});
}

Json read_document(const CollectionInput& input, const string& path,
                   BcrSourceVersions& result, string& missing) {
    const auto it = input.documents.find(path);
    if (it == input.documents.end()) {
        missing = "document not supplied";
        issue(result, path, "missing_document", missing);
        return nullptr;
    }
    Json document = Json::parse(it->second, nullptr, false);
    if (document.is_discarded() || !document.is_object()) {
        missing = "document is not a valid JSON object";
        issue(result, path, "invalid_document", missing);
        return nullptr;
    }
    return document;
}

} // namespace

BcrSourceVersions parse_bcr_source_versions(const CollectionInput& input,
                                            const string& name) {
    BcrSourceVersions result;
    if (!safe_component(name)) {
        issue(result, "", "invalid_name", "Module name must be a single path component");
        return result;
    }
    const string metadata_path = "modules/" + name + "/metadata.json";
    string missing;
    const Json metadata = read_document(input, metadata_path, result, missing);
    if (metadata.is_null()) return result;
    const auto versions = metadata.find("versions");
    if (versions == metadata.end() || !versions->is_array()) {
        issue(result, metadata_path, "invalid_versions", "Expected a versions array");
        return result;
    }
    Json yanked = Json::object();
    const auto yank_it = metadata.find("yanked_versions");
    if (yank_it != metadata.end()) {
        if (yank_it->is_object()) yanked = *yank_it;
        else issue(result, metadata_path, "invalid_yanks", "Expected a yanked_versions object");
    }

    // Preserve registry order, including versions mentioned only in the yank map.
    std::set<string> seen;
    std::vector<string> ordered;
    auto remember = [&](const string& version) {
        if (!safe_component(version)) {
            issue(result, metadata_path, "invalid_version", "Version must be a single path component");
        } else if (seen.insert(version).second) {
            ordered.push_back(version);
        }
    };
    for (const auto& version : *versions) {
        if (version.is_string()) remember(version.get<string>());
        else issue(result, metadata_path, "invalid_version", "Expected a version string");
    }
    for (auto it = yanked.begin(); it != yanked.end(); ++it) remember(it.key());

    for (const auto& version : ordered) {
        const string path = "modules/" + name + "/" + version + "/source.json";
        string reason;
        const Json source = read_document(input, path, result, reason);
        const auto yank = yanked.find(version);
        const bool is_yanked = yank != yanked.end();
        if (is_yanked && !yank->is_string())
            issue(result, metadata_path, "invalid_yank_reason", "Expected a string yank reason for " + version);

        // Keep the complete originals even when particular fields are absent,
        // malformed or introduced by a newer registry schema.
        Json details = {{"registry", input.registry}, {"snapshot", input.snapshot},
                        {"module_metadata_path", metadata_path}, {"source_path", path},
                        {"module_metadata", metadata}, {"source_manifest", source},
                        {"yanked", is_yanked}, {"yank_reason", nullptr},
                        {"missing_material_reason", nullptr}};
        if (is_yanked) details["yank_reason"] = *yank;
        if (!reason.empty()) details["missing_material_reason"] = reason;
        if (source.is_object()) {
            for (const char* key : {"url", "urls", "integrity", "sha256", "strip_prefix",
                                    "patches", "patch_strip", "type", "platforms",
                                    "platform_compatibility", "constraints"}) {
                const auto field = source.find(key);
                if (field != source.end()) details[key] = *field;
            }
        }
        for (const char* key : {"platforms", "platform_compatibility", "constraints"}) {
            const auto field = metadata.find(key);
            if (field != metadata.end() && !details.contains(key)) details[key] = *field;
        }
        const string id = name + "@" + version;
        result.records.push_back({{"name", name}, {"version", version}, {"native_id", id},
                                  {"revision", Json::object()}, {"variant", Json::object()},
                                  {"dependencies", Json::array()}, {"metadata", details},
                                  {"source_path", path}});
    }
    return result;
}

} // namespace cx::upstream_native
