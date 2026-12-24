// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

namespace cx::cps::project {

struct Dependency {
    string package;
    string version;
    Strings components;
    SearchOptions search;
    string preferred_configuration;
    bool exact = false;
    std::optional<Path> descriptor;
};

// Only an explicit `cps` string marks this JSON object as a CPS dependency.
bool is_cps_dependency(const Json& value);

// Parse one CX TOML-derived JSON dependency object. `package_root` is the
// declaring package's root and is used to anchor relative paths.
Result<Dependency> parse_dependency(const Json& value, const Path& package_root,
                                    std::string_view requested_package = {},
                                    const Strings& requested_components = {});

} // namespace cx::cps::project
