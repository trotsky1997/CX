// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "cli_directory_take.hpp"

namespace cx::cli {
inline constexpr std::string_view directory_description =
    "Change working directory before project discovery and command execution (global prefix only)";

inline Json manifest_text_array(const Strings& values) {
    Json array = Json::array();
    for (const auto& value : values) array.push_back(Json(value));
    return array;
}

inline Json global_path_option(const string& name, const Strings& names, const string& description) {
    Json option = Json::object();
    option["name"] = name;
    option["names"] = manifest_text_array(names);
    option["scope"] = "global-prefix";
    option["type"] = "PATH";
    option["arity"] = 1;
    option["required"] = false;
    option["repeated"] = false;
    option["positional"] = false;
    option["description"] = description;
    return option;
}

inline Json directory_manifest() {
    const string name(directory_long.data(), directory_long.size());
    const string alias(directory_short.data(), directory_short.size());
    return global_path_option(name, {alias, name}, string(directory_description.data(), directory_description.size()));
}
inline void change_directory(const string &directory) {
    std::error_code ec;
    fs::current_path(cx::path(directory),ec);
    if (ec)
        fail("directory", "cannot change directory to " + directory + ": " + ec.message());
}
} // namespace cx::cli
