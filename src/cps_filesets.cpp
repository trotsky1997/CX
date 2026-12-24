// SPDX-License-Identifier: Apache-2.0
#include "cps_filesets.hpp"

#include <filesystem>
#include <string>

namespace cx::cps {
namespace {

Error fileset_error(const Package& package, string code, string message) {
    return Error{std::move(code), std::move(message), package.descriptor};
}

bool safe_relative_file(const std::filesystem::path& path) {
    if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory())
        return false;
    for (const auto& part : path) {
        if (part == ".." || part == "." || part.empty()) return false;
    }
    return true;
}

} // namespace

Result<std::vector<FileSetEntry>> expand_file_sets(const Package& package,
                                                    const Json& component) {
    if (!component.is_object())
        return std::unexpected(fileset_error(package, "invalid_file_sets",
                                             "component must be an object"));

    const auto sets_it = component.find("file_sets");
    if (sets_it == component.end()) return std::vector<FileSetEntry>{};
    if (!sets_it->is_array())
        return std::unexpected(fileset_error(package, "invalid_file_sets",
                                             "file_sets must be an array"));

    std::vector<FileSetEntry> entries;
    for (const auto& set : *sets_it) {
        if (!set.is_object())
            return std::unexpected(fileset_error(package, "invalid_file_set",
                                                 "each file set must be an object"));
        const auto type_it = set.find("type");
        const auto root_it = set.find("root");
        const auto files_it = set.find("files");
        if (type_it == set.end() || !type_it->is_string() ||
            root_it == set.end() || !root_it->is_string() ||
            files_it == set.end() || !files_it->is_array())
            return std::unexpected(fileset_error(package, "invalid_file_set",
                "file set requires string type, string root, and files array"));

        const string type = type_it->get<string>();
        if (type != "includes" && type != "embeds")
            return std::unexpected(fileset_error(package, "unsupported_file_set_type",
                                                 "unsupported file set type: " + type));

        const string root_spelling = root_it->get<string>();
        auto expanded_root = expand_path(package, root_spelling);
        if (!expanded_root) return std::unexpected(expanded_root.error());
        const std::filesystem::path root_path = expanded_root->string();

        for (const auto& file_value : *files_it) {
            if (!file_value.is_string())
                return std::unexpected(fileset_error(package, "invalid_file_set_file",
                                                     "file set entries must be strings"));
            const string file = file_value.get<string>();
            const std::filesystem::path relative(file);
            if (!safe_relative_file(relative))
                return std::unexpected(fileset_error(package, "unsafe_file_set_path",
                    "file set path must be a non-empty relative path without dot segments: " + file));

            const auto resolved = (root_path / relative).lexically_normal();
            const string logical = (std::filesystem::path(root_spelling) / relative)
                                       .lexically_normal().generic_string();
            entries.push_back(FileSetEntry{type, logical, Path(resolved)});
        }
    }
    return entries;
}

} // namespace cx::cps
