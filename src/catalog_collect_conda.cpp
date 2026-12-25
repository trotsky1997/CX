// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <set>
#include <string>

namespace cx::upstream_native {
namespace {

string basename(const string& path) {
    const auto pos = path.find_last_of("/\\");
    return pos == string::npos ? path : path.substr(pos + 1);
}

string subdir_from_path(const string& path) {
    const auto file = path.find_last_of("/\\");
    if (file == string::npos || file == 0) return "";
    const auto prev = path.find_last_of("/\\", file - 1);
    const auto start = prev == string::npos ? 0 : prev + 1;
    return path.substr(start, file - start);
}

string json_string(const Json& object, const char* key) {
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<string>() : string{};
}

Json string_array(const Json& value) {
    Json result = Json::array();
    if (value.is_array()) {
        for (const auto& item : value) {
            if (item.is_string()) result.push_back(item);
        }
    }
    return result;
}

Json dependency_list(const Json& info) {
    Json result = Json::array();
    const auto add = [&result](const Json& entries, const char* role) {
        if (!entries.is_array()) return;
        for (const auto& entry : entries) {
            if (!entry.is_string()) continue;
            const string requirement = entry.get<string>();
            const auto end = requirement.find_first_of(" <>=!~[");
            const string name = requirement.substr(0, end);
            if (name.empty()) continue;
            result.push_back(Json{{"name", name}, {"requirement", requirement}, {"role", role}});
        }
    };
    add(info.value("depends", Json::array()), "depends");
    add(info.value("constrains", Json::array()), "constrains");
    return result;
}

} // namespace

CollectionResult collect_conda(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "conda", bounds);
    std::set<string> full_subdirs;
    for (const auto& entry : input.documents) {
        if (basename(entry.first) == "repodata.json") {
            const string subdir = subdir_from_path(entry.first);
            if (!subdir.empty()) full_subdirs.insert(subdir);
        }
    }

    Json removed_entries = Json::array();
    Json platforms = Json::array();
    for (const auto& [path, text] : input.documents) {
        (void)text;
        const string file = basename(path);
        const bool partial = file == "current_repodata.json";
        if (!partial && file != "repodata.json") continue;
        const string subdir = subdir_from_path(path);
        if (partial && !subdir.empty() && full_subdirs.count(subdir)) continue;
        if (subdir.empty()) {
            builder.issue(path, "missing_subdir", "repodata path must identify its platform subdir");
            continue;
        }
        if (partial)
            builder.issue(path, "partial_repodata", "current_repodata.json is a reduced index; full repodata.json was not supplied");

        Json document = builder.json_document(path);
        if (!document.is_object()) {
            builder.issue(path, "invalid_repodata", "repodata document must be a JSON object");
            continue;
        }
        const auto declared_info = document.find("info");
        if (declared_info != document.end() &&
            (!declared_info->is_object() ||
             (declared_info->contains("subdir") &&
              json_string(*declared_info, "subdir") != subdir))) {
            builder.issue(path, "invalid_repodata_subdir",
                          "repodata info must be an object and declared subdir must match its path");
            continue;
        }
        platforms.push_back({{"subdir", subdir}, {"sourcePath", path}, {"partial", partial}});

        const bool has_packages = document.find("packages") != document.end();
        const bool has_conda = document.find("packages.conda") != document.end();
        if (!has_packages && !has_conda)
            builder.issue(path, "missing_section", "repodata must contain packages or packages.conda");
        for (const char* section : {"packages", "packages.conda"}) {
            const auto entries = document.find(section);
            if (entries == document.end()) continue;
            if (!entries->is_object()) {
                builder.issue(path, "invalid_section", string("repodata section ") + section + " must be an object");
                continue;
            }
            for (auto it = entries->begin(); it != entries->end(); ++it) {
                const string native_filename = it.key();
                const Json& info = it.value();
                if (!info.is_object()) {
                    builder.issue(path, "invalid_package", string("package metadata is not an object: ") + native_filename);
                    continue;
                }
                if (info.contains("subdir") && json_string(info, "subdir") != subdir) {
                    builder.issue(path, "invalid_package_subdir",
                                  "package subdir must match repodata path: " + native_filename);
                    continue;
                }
                const string name = json_string(info, "name");
                const string version = json_string(info, "version");
                const string build = json_string(info, "build");
                if (name.empty() || version.empty() || build.empty()) {
                    builder.issue(path, "incomplete_package", string("package requires name, version, and build: ") + native_filename);
                    continue;
                }
                const string format = string(section) == "packages.conda" ? "conda" : "tar.bz2";
                const string native_id = subdir + ":" + format + ":" + native_filename;
                Json revision{{"build", build}, {"build_number", info.value("build_number", 0)},
                              {"subdir", subdir}, {"format", format}, {"filename", native_filename}};
                Json variant{{"subdir", subdir}, {"format", format}};
                Json metadata{{"license", json_string(info, "license")},
                              {"timestamp", info.value("timestamp", Json())},
                              {"size", info.value("size", Json())},
                              {"depends", string_array(info.value("depends", Json::array()))},
                              {"constrains", string_array(info.value("constrains", Json::array()))}};
                builder.add(name, version, native_id, std::move(revision), std::move(variant),
                            dependency_list(info), std::move(metadata), path);
            }
        }

        const auto removed = document.find("removed");
        if (removed != document.end() && !removed->is_array()) {
            builder.issue(path, "invalid_removed", "repodata removed field must be an array of native filenames");
        } else if (removed != document.end()) {
            for (const auto& item : *removed) {
                if (!item.is_string()) {
                    builder.issue(path, "invalid_removed_entry", "removed entries must be native filename strings");
                    continue;
                }
                removed_entries.push_back({{"subdir", subdir}, {"filename", item}, {"sourcePath", path}});
            }
        }
    }

    auto result = builder.finish("explicit_full_repodata_with_current_fallback", false);
    result.coverage["platforms"] = std::move(platforms);
    result.coverage["removed"] = std::move(removed_entries);
    return result;
}

} // namespace cx::upstream_native
