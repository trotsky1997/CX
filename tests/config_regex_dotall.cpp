// SPDX-License-Identifier: Apache-2.0
#include "config_patterns.hpp"

#include <string>

int main() {
    using namespace cx;

    const string field = "selection.tests.include[0]";
    const string multiline = "first\nsecond";

    const Json linear_dotall = {
        {"regex", "first.*second"},
        {"engine", "linear"},
        {"mode", "full"},
        {"flags", Json::array({"dotall"})},
        {"max-steps", 10000}
    };
    const auto full = parse_config_pattern(linear_dotall, field);
    if (!config_pattern_matches(full, multiline) ||
        !config_pattern_matches(full, "firstsecond") ||
        config_pattern_matches(full, "xfirst\nsecond")) {
        return 1;
    }

    const Json linear_s = {
        {"regex", "FIRST.*SECOND"},
        {"engine", "linear"},
        {"mode", "search"},
        {"flags", Json::array({"ignore-case", "multiline", "s"})}
    };
    const auto search = parse_config_pattern(linear_s, field);
    if (!config_pattern_matches(search, "prefix first\nsecond suffix")) {
        return 2;
    }

    const Json ordinary = {
        {"regex", "first.*second"},
        {"engine", "linear"}
    };
    const auto without_dotall = parse_config_pattern(ordinary, field);
    if (config_pattern_matches(without_dotall, multiline) ||
        !config_pattern_matches(without_dotall, "first second")) {
        return 3;
    }

    for (const string& flag : {string("dotall"), string("s")}) {
        for (const bool explicit_engine : {false, true}) {
            Json enabled = {
                {"regex", "first.*second"},
                {"flags", Json::array({"ignore-case", flag})}
            };
            if (explicit_engine) enabled["engine"] = "ecmascript";
            const auto pattern = parse_config_pattern(enabled, field);
            if (!config_pattern_matches(pattern, multiline)) return 4;
        }
    }

    const Json literal_dot={{"regex","first[.]second"},{"flags",Json::array({"dotall"})}};
    const auto character_class=parse_config_pattern(literal_dot,field);
    if(!config_pattern_matches(character_class,"first.second") || config_pattern_matches(character_class,multiline))return 5;

    const Json duplicate = {
        {"regex", "."},
        {"engine", "linear"},
        {"flags", Json::array({"dotall", "s"})}
    };
    try {
        (void)parse_config_pattern(duplicate, field);
        return 6;
    } catch (const ConfigPatternError& error) {
        if (error.field != field + ".flags[1]" || error.reason != "duplicate dotall flag") {
            return 7;
        }
    }

    const auto literal = parse_config_pattern(Json("first.*second"), field);
    if (!config_pattern_matches(literal, "first.*second") ||
        config_pattern_matches(literal, multiline)) {
        return 8;
    }
    return 0;
}
