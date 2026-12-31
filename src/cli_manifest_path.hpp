// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cli_directory.hpp"
#include "cli_manifest_path_supported.hpp"

namespace cx::cli {
inline Json manifest_path_manifest() {
    Json option = global_path_option("--manifest-path", {"--manifest-path"},
        "Select an existing cx.toml for project queries and planning, build, run, check, test, lock, sync, add, remove, pkg tree, update or pkg why without changing cwd; relative to the selected --directory (if any)");
    Json paths = Json::array();
    for (const char* name : manifest_path_handlers)
        paths.push_back(manifest_text_array(canonical_path(name)));
    option["supportedPaths"] = std::move(paths);
    return option;
}
inline Path manifest_directory(const string &input) {
    const auto file = cx::path(input);
    if (file.filename() != cx::path("cx.toml"))
        fail("manifest-path","--manifest-path must name an existing cx.toml file (not a directory or alternate manifest name)");
    std::error_code ec;
    const auto status = fs::symlink_status(file,ec);
    if (ec || !fs::is_regular_file(status))
        fail("manifest-path","--manifest-path requires an existing regular cx.toml file: " + input);
    const auto directory = file.parent_path().empty() ? fs::current_path() : file.parent_path();
    return fs::canonical(directory);
}
} // namespace cx::cli
