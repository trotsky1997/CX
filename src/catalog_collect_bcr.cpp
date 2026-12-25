// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"
#include "catalog_bcr_module_deps.hpp"

#include <optional>

namespace cx::upstream_native {
namespace {

struct YankedState {
    bool yanked = false;
    Json reason = nullptr;
};

YankedState yanked_state(const Json& metadata, const string& version) {
    YankedState state;
    if (!metadata.contains("yanked_versions")) return state;
    const Json& yanked = metadata.at("yanked_versions");
    if (yanked.is_object() && yanked.contains(version)) {
        state.yanked = true;
        state.reason = yanked.at(version);
    } else if (yanked.is_array()) {
        for (const auto& item : yanked) {
            if (item.is_string() && item == version) {
                state.yanked = true;
                return state;
            }
            if (item.is_object() && item.contains("version") && item.at("version") == version) {
                state.yanked = true;
                if (item.contains("reason")) state.reason = item.at("reason");
                return state;
            }
        }
    }
    return state;
}

// Resolve only logical paths inside the supplied version directory.
// Snapshot contents are never fetched or executed.
std::optional<string> local_path(const string& base, const string& relative) {
    if (relative.empty() || relative.front() == '/' || relative.find('\\') != string::npos ||
        relative.find(':') != string::npos) return std::nullopt;
    string normalized;
    std::size_t start = 0;
    while (start < relative.size()) {
        const auto end = relative.find('/', start);
        const string part = relative.substr(start, end == string::npos ? string::npos : end - start);
        if (part == "..") return std::nullopt;
        if (!part.empty() && part != ".") {
            if (!normalized.empty()) normalized += "/";
            normalized += part;
        }
        if (end == string::npos) break;
        start = end + 1;
    }
    if (normalized.empty()) return std::nullopt;
    return base + normalized;
}

void collect_local_file(CollectionBuilder& builder, const string& base, const string& relative,
                        const Json& declaration, Json& files) {
    const auto path = local_path(base, relative);
    Json entry = {{"path", relative}, {"declaration", declaration}, {"supplied", false}};
    if (!path) {
        builder.issue(base + relative, "invalid_local_path", "BCR local file path is invalid");
    } else {
        entry["sourcePath"] = *path;
        const auto it = builder.input().documents.find(*path);
        if (it == builder.input().documents.end()) {
            builder.issue(*path, "missing_local_file", "Listed BCR local file was not supplied");
        } else {
            entry["supplied"] = true;
            entry["content"] = it->second;
        }
    }
    files.push_back(std::move(entry));
}

Json collect_patches(CollectionBuilder& builder, const Json& source, const string& base) {
    Json patches = Json::array();
    if (!source.contains("patches")) return patches;
    const Json& listed = source.at("patches");
    if (listed.is_object()) {
        for (auto it = listed.begin(); it != listed.end(); ++it)
            collect_local_file(builder, base + "patches/", it.key(), it.value(), patches);
    } else if (listed.is_array()) {
        for (const auto& item : listed) {
            if (item.is_string())
                collect_local_file(builder, base + "patches/", item.get<string>(), item, patches);
            else
                builder.issue(base + "source.json", "invalid_patches", "BCR patch entries must be paths");
        }
    } else {
        builder.issue(base + "source.json", "invalid_patches", "BCR patches must be an array or object");
    }
    return patches;
}

} // namespace

CollectionResult collect_bcr(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "bcr", bounds);
    const string prefix = "modules/";
    std::set<string> modules;
    for (const auto& [path, unused] : input.documents) {
        (void)unused;
        if (path.compare(0, prefix.size(), prefix) != 0) continue;
        const auto slash = path.find('/', prefix.size());
        if (slash == string::npos) continue;
        const string name = path.substr(prefix.size(), slash - prefix.size());
        if (!name.empty() && path.substr(slash) == "/metadata.json") modules.insert(name);
    }

    for (const auto& name : modules) {
        const string metadata_path = prefix + name + "/metadata.json";
        Json metadata = builder.json_document(metadata_path);
        if (!metadata.is_object()) {
            builder.issue(metadata_path, "invalid_metadata", "BCR module metadata is missing or invalid");
            continue;
        }
        Json versions = metadata.value("versions", Json::array());
        if (!versions.is_array() && !versions.is_object()) {
            builder.issue(metadata_path, "invalid_versions", "BCR metadata versions must be an array or object");
            continue;
        }
        std::vector<string> listed;
        if (versions.is_array()) {
            for (const auto& item : versions)
                if (item.is_string()) listed.push_back(item.get<string>());
        } else {
            for (auto it = versions.begin(); it != versions.end(); ++it) listed.push_back(it.key());
        }

        // Yanked-only coordinates remain observations even when absent from
        // the normal version list. Preserve the list order and append each
        // additional explicitly named yanked release once.
        std::set<string> seen(listed.begin(), listed.end());
        const auto remember_yanked = [&](const string& version) {
            if (version.empty()) {
                builder.issue(metadata_path, "invalid_yanked_version", "BCR yanked release requires a version string");
            } else if (seen.insert(version).second) {
                listed.push_back(version);
            }
        };
        const auto yanked_entries = metadata.find("yanked_versions");
        if (yanked_entries != metadata.end()) {
            if (yanked_entries->is_object()) {
                for (auto it = yanked_entries->begin(); it != yanked_entries->end(); ++it)
                    remember_yanked(it.key());
            } else if (yanked_entries->is_array()) {
                for (const auto& item : *yanked_entries) {
                    if (item.is_string()) remember_yanked(item.get<string>());
                    else if (item.is_object() && item.contains("version") && item.at("version").is_string())
                        remember_yanked(item.at("version").get<string>());
                    else builder.issue(metadata_path, "invalid_yanked_version", "BCR yanked release requires a version string");
                }
            } else {
                builder.issue(metadata_path, "invalid_yanked_versions", "BCR yanked_versions must be an array or object");
            }
        }

        for (const auto& version : listed) {
            const string version_path = prefix + name + "/" + version + "/";
            const string source_path = version_path + "source.json";
            const string module_path = version_path + "MODULE.bazel";
            if (!input.documents.contains(source_path)) {
                builder.issue(source_path, "missing_source", "Listed BCR version has no source.json");
                continue;
            }
            Json source = builder.json_document(source_path);
            if (!source.is_object()) continue;
            if (!input.documents.contains(module_path)) {
                builder.issue(module_path, "missing_module", "Listed BCR version has no MODULE.bazel");
                continue;
            }

            Json revision = Json::object();
            for (const char* key : {"integrity", "sha256", "commit", "tag", "strip_prefix"})
                if (source.contains(key)) revision[key] = source.at(key);
            const YankedState yanked = yanked_state(metadata, version);
            Json variant = {{"yanked", yanked.yanked}};
            if (yanked.reason != nullptr) variant["yankedReason"] = yanked.reason;
            auto module_deps = parse_bcr_module_deps(input.documents.at(module_path), module_path);
            for (const auto& issue : module_deps.issues)
                builder.issue(module_path, issue.value("code", string("unsupported_module_dependency")), issue.value("message", string("MODULE.bazel contains a nonliteral dependency declaration")));
            Json record_metadata = {{"source", source}, {"bcr_metadata", metadata},
                                    {"module_bazel", input.documents.at(module_path)}};
            record_metadata["moduleDependencyIssues"] = module_deps.issues;
            record_metadata["patches"] = collect_patches(builder, source, version_path);
            if (source.contains("patch_strip")) record_metadata["patch_strip"] = source.at("patch_strip");
            if (source.contains("url")) record_metadata["url"] = source.at("url");
            if (versions.is_object() && versions.contains(version))
                record_metadata["version_metadata"] = versions.at(version);
            builder.add(name, version, "bcr:" + name + "@" + version,
                        std::move(revision), std::move(variant), std::move(module_deps.dependencies),
                        std::move(record_metadata), source_path);
        }
    }
    return builder.finish("modules", false);
}

} // namespace cx::upstream_native
