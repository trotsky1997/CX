// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "config_patterns.hpp"

#include <cstddef>
#include <optional>

namespace cx {

enum class ConfigPathPatternMode { glob, literal, regex };
enum class ConfigPathRuleAction { include, exclude };

struct ConfigPathRuleMatch {
    std::size_t index = 0;
    string selector;
    string field;
    ConfigPathRuleAction action = ConfigPathRuleAction::include;
    ConfigPathPatternMode mode = ConfigPathPatternMode::literal;
    Json pattern;
};

struct ConfigPathPatternExplanation {
    string selector;
    string normalized_path;
    bool included = false;
    bool has_includes = false;
    std::optional<ConfigPathRuleMatch> first_include;
    std::optional<ConfigPathRuleMatch> first_exclude;
};

// Rules are an array of objects with selector, action, mode and pattern.
// action is include or exclude. mode is glob, literal or regex.
// Literal and glob patterns are strings. Regex patterns are strings or
// configuration regex objects accepted by parse_config_pattern.
// Selectors are compared exactly. Rule indices refer to the original array.
// The first matching include and exclude are reported independently. An
// exclusion vetoes inclusion. With no includes for the selector, paths are
// included by default. All rules are parsed before matching begins.
// The result owns its strings and JSON values. No filesystem access occurs.
ConfigPathPatternExplanation explain_config_path_patterns(
    const string& selector, const string& path, const Json& rules,
    const string& field = "patterns");

// Convert separators to '/', remove redundant separators and dot segments,
// and resolve lexical parent segments without accessing the filesystem.
string normalize_config_pattern_path(const string& path);
Json explain_native_config_path(const Json& native, const string& selector, const string& path);

// Build the same diagnostic shape as other configuration pattern errors.
Json config_path_pattern_problem(const Path& manifest, const ConfigPatternError& error);

} // namespace cx
