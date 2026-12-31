// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <cx/regex/linear.hpp>
#include <cx/regex/regex_types.hpp>
#include <optional>
namespace cx {
struct ConfigPatternError : internal::Failure {
    string field, reason, phase;
    std::optional<RegexError> regex_error;
    ConfigPatternError(string field, string reason,
                       std::optional<RegexError> regex_error = {}, string phase = "parse");
};
Json config_pattern_problem(const Path &manifest, const ConfigPatternError &);
[[noreturn]] void locate_config_pattern_error(const Path &manifest, const ConfigPatternError &);
enum class ConfigPatternKind { literal, regex };
struct ConfigPattern {
    ConfigPatternKind kind = ConfigPatternKind::literal;
    string value;
    bool search = false;
    std::shared_ptr<LinearRegexProgram> linear_compiled;
    std::size_t max_steps=0;
    string field;
};
ConfigPattern parse_config_pattern(const Json& value, const string& field);
bool config_pattern_matches(const ConfigPattern&, const string& value);
Strings filter_config_values(const Strings& values, const Json& includes,
                             const Json& excludes, const string& field);
void expand_native_patterns(Json& native, const Path& project_root);
} // namespace cx
