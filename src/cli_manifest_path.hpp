// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cli_directory.hpp"

namespace cx::cli {
inline bool manifest_path_supported(std::string_view handler) {
    // Opt in to handlers that construct Project from the explicit directory.
    // Project run/check/test are explicit; standalone source run/check is rejected
    // by dispatch instead of silently changing its meaning.
    return handler == "config" || handler == "metadata" || handler == "plan" || handler == "build" ||
           handler == "run" || handler == "check" || handler == "test" || handler == "lock" || handler == "sync" ||
           handler == "add" || handler == "remove" || handler == "tree" || handler == "update" || handler == "why";
}
inline Json manifest_path_manifest() {
    return {{"name","--manifest-path"},{"names",{"--manifest-path"}},
            {"scope","global-prefix"},{"arity",1},{"type","PATH"},{"required",false},
            {"repeated",false},{"positional",false},
            {"supportedPaths",Json::array({Strings{"project","config"},Strings{"project","metadata"},Strings{"project","plan"},Strings{"build"},Strings{"run"},Strings{"check"},Strings{"test"},Strings{"lock"},Strings{"sync"},Strings{"add"},Strings{"remove"},Strings{"pkg","tree"},Strings{"update"},Strings{"pkg","why"}})},
            {"description","Select an existing cx.toml for project queries and planning, build, run, check, test, lock, sync, add, remove, pkg tree, update or pkg why without changing cwd; relative to the selected --directory (if any)"}};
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
