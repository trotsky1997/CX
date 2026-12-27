// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "cli_directory_take.hpp"

namespace cx::cli {
inline constexpr std::string_view directory_description =
    "Change working directory before project discovery and command execution (global prefix only)";

inline Json directory_manifest() {
    return {{"name",directory_long},{"names",{directory_short,directory_long}},
            {"scope","global-prefix"},{"type","PATH"},{"arity",1},
            {"required",false},{"repeated",false},{"positional",false},
            {"description",directory_description}};
}
inline void change_directory(const string &directory) {
    std::error_code ec;
    fs::current_path(cx::path(directory),ec);
    if (ec)
        fail("directory", "cannot change directory to " + directory + ": " + ec.message());
}
} // namespace cx::cli
