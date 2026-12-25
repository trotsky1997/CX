// SPDX-License-Identifier: Apache-2.0
#include "config_patterns.hpp"
#include "manifest.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cx {
namespace {

std::string_view regex_error_code_name(RegexErrorCode code) noexcept {
    switch (code) {
    case RegexErrorCode::invalid_pattern:
        return "invalid_pattern";
    case RegexErrorCode::unsupported_flag:
        return "unsupported_flag";
    case RegexErrorCode::pattern_limit:
        return "pattern_limit";
    case RegexErrorCode::input_limit:
        return "input_limit";
    case RegexErrorCode::capture_limit:
        return "capture_limit";
    case RegexErrorCode::match_limit:
        return "match_limit";
    case RegexErrorCode::output_limit:
        return "output_limit";
    case RegexErrorCode::invalid_range:
        return "invalid_range";
    case RegexErrorCode::invalid_regex:
        return "invalid_regex";
    case RegexErrorCode::cancelled: return "cancelled";
    case RegexErrorCode::engine_error:
        return "engine_error";
    }
    return "engine_error";
}

string child_field(const string& base, std::string_view suffix) {
    if (base.empty()) {
        return string(suffix);
    }
    string out;
    out.reserve(base.size() + 1 + suffix.size());
    out.append(base);
    out.push_back('.');
    out.append(suffix);
    return out;
}

string indexed_field(const string& base, std::size_t index) {
    return base + "[" + std::to_string(index) + "]";
}

string field_error(const string& field, std::string_view reason) {
    if (field.empty()) {
        return string(reason);
    }
    string out;
    out.reserve(field.size() + 2 + reason.size());
    out.append(field);
    out.append(": ");
    out.append(reason);
    return out;
}

[[noreturn]] void invalid_pattern(const string& field, const string& reason,
                                  std::optional<RegexError> error = {},
                                  const string& phase = "parse") {
    throw ConfigPatternError(field, reason, error, phase);
}

struct ParsedRegexFlags {
    RegexOptions options{};
    std::optional<std::size_t> dotall_index;
};

ParsedRegexFlags parse_regex_flags(const Json& flags_json, const string& flags_field) {
    if (!flags_json.is_array()) {
        invalid_pattern(flags_field, "expected array");
    }

    ParsedRegexFlags flags;
    for (std::size_t i = 0; i < flags_json.size(); ++i) {
        const string item_field = indexed_field(flags_field, i);
        const Json& item = flags_json[i];
        if (!item.is_string()) {
            invalid_pattern(item_field, "expected string");
        }
        const string& flag = item.get_ref<const string&>();
        if (flag == "ignore-case") {
            if (flags.options.ignore_case) {
                invalid_pattern(item_field, "duplicate flag 'ignore-case'");
            }
            flags.options.ignore_case = true;
        } else if (flag == "multiline") {
            if (flags.options.multiline) {
                invalid_pattern(item_field, "duplicate flag 'multiline'");
            }
            flags.options.multiline = true;
        } else if (flag == "dotall" || flag == "s") {
            if (flags.dotall_index.has_value()) {
                invalid_pattern(item_field, "duplicate dotall flag");
            }
            flags.dotall_index = i;
            flags.options.dot_matches_newline = true;
        } else {
            invalid_pattern(item_field, "unknown flag");
        }
    }
    return flags;
}

std::vector<ConfigPattern> parse_pattern_array(const Json& arr, const string& arr_field) {
    if (!arr.is_array()) {
        invalid_pattern(arr_field, "expected array");
    }
    std::vector<ConfigPattern> patterns;
    patterns.reserve(arr.size());
    for (std::size_t i = 0; i < arr.size(); ++i) {
        patterns.push_back(parse_config_pattern(arr[i], indexed_field(arr_field, i)));
    }
    return patterns;
}

} // namespace

ConfigPatternError::ConfigPatternError(string path, string why,
                                       std::optional<RegexError> error, string stage)
    : internal::Failure("config_pattern", field_error(path, why)),
      field(std::move(path)), reason(std::move(why)), phase(std::move(stage)),
      regex_error(error) {
    diagnostics = Json::array({config_pattern_problem({}, *this)});
}

ConfigPattern parse_config_pattern(const Json& value, const string& field) {
    if (value.is_string()) {
        ConfigPattern pattern;
        pattern.kind = ConfigPatternKind::literal;
        pattern.value = value.get_ref<const string&>();
        pattern.field = field;
        return pattern;
    }

    if (!value.is_object()) {
        invalid_pattern(field, "expected string or object");
    }

    for (const auto& entry : value.items()) {
        const string& key = entry.key();
        if (key != "regex" && key != "mode" && key != "flags" && key != "engine" && key != "max-steps") {
            invalid_pattern(child_field(field, toml_key(key)), "unknown key");
        }
    }

    const string regex_field = child_field(field, "regex");
    const auto regex_it = value.find("regex");
    if (regex_it == value.end()) {
        invalid_pattern(regex_field, "missing required key");
    }
    if (!regex_it->is_string()) {
        invalid_pattern(regex_field, "expected string");
    }

    bool search = false;
    const auto mode_it = value.find("mode");
    if (mode_it != value.end()) {
        const string mode_field = child_field(field, "mode");
        if (!mode_it->is_string()) {
            invalid_pattern(mode_field, "expected string");
        }
        const string& mode = mode_it->get_ref<const string&>();
        if (mode == "full") {
            search = false;
        } else if (mode == "search") {
            search = true;
        } else {
            invalid_pattern(mode_field, "expected 'full' or 'search'");
        }
    }

    ParsedRegexFlags flags;
    const auto flags_it = value.find("flags");
    if (flags_it != value.end()) {
        flags = parse_regex_flags(*flags_it, child_field(field, "flags"));
    }
    const RegexOptions& options = flags.options;

    const string& raw_pattern = regex_it->get_ref<const string&>();
    const auto pattern_tv = TextView::check(std::string_view(raw_pattern));
    if (!pattern_tv.has_value()) {
        invalid_pattern(regex_field, "invalid UTF-8");
    }

    string engine = "ecmascript";
    if (value.contains("engine")) {
        if (!value.at("engine").is_string()) {
            invalid_pattern(child_field(field, "engine"), "expected string");
        }
        engine = value.at("engine").get<string>();
        if (engine != "ecmascript" && engine != "linear") {
            invalid_pattern(child_field(field, "engine"), "expected ecmascript or linear");
        }
    }
    if (engine == "linear") {
        LinearRegexOptions linear;
        linear.ignore_case = options.ignore_case;
        linear.multiline = options.multiline;
        linear.dot_matches_newline = options.dot_matches_newline;
        linear.max_pattern_bytes = std::min(linear.max_pattern_bytes, options.max_pattern_bytes);
        linear.max_input_bytes = options.max_input_bytes;
        if (value.contains("max-steps")) {
            const auto& count = value.at("max-steps");
            if (!count.is_number_integer() || count <= 0 || count > 100000000) {
                invalid_pattern(child_field(field, "max-steps"), "expected integer in 1..100000000");
            }
            linear.max_steps = count.get<std::size_t>();
        }
        auto compiled = LinearRegex::compile(raw_pattern, linear);
        if (!compiled) {
            invalid_pattern(regex_field, "linear regex compilation failed",
                            RegexError{RegexErrorCode::invalid_pattern, compiled.error().offset, true});
        }
        ConfigPattern pattern;
        pattern.kind = ConfigPatternKind::regex;
        pattern.value = raw_pattern;
        pattern.search = search;
        pattern.linear_compiled = std::make_shared<LinearRegex>(std::move(*compiled));
        pattern.field = field;
        return pattern;
    }
    if (value.contains("max-steps")) {
        invalid_pattern(child_field(field, "max-steps"), "requires engine=linear");
    }
    auto compiled = Regex::compile(*pattern_tv, options);
    if (!compiled.has_value()) {
        const string reason = "regex compile failed (" +
                              string(regex_error_code_name(compiled.error().code)) + ")";
        invalid_pattern(regex_field, reason, compiled.error());
    }

    ConfigPattern pattern;
    pattern.kind = ConfigPatternKind::regex;
    pattern.value = raw_pattern;
    pattern.search = search;
    pattern.compiled = std::make_shared<Regex>(std::move(*compiled));
    pattern.field = field;
    return pattern;
}

bool config_pattern_matches(const ConfigPattern& pattern, const string& value) {
    if (pattern.kind == ConfigPatternKind::literal) {
        return value == pattern.value;
    }
    if (pattern.kind != ConfigPatternKind::regex) {
        invalid_pattern(pattern.field, "unsupported pattern kind", {}, "match");
    }
    if (!pattern.compiled && !pattern.linear_compiled) {
        invalid_pattern(pattern.field, "missing compiled regex", {}, "match");
    }

    const auto input_tv = TextView::check(std::string_view(value));
    if (!input_tv.has_value()) {
        invalid_pattern(pattern.field, "input is not valid UTF-8", {}, "match");
    }

    if (pattern.linear_compiled) {
        auto match = pattern.search ? pattern.linear_compiled->search(value)
                                    : pattern.linear_compiled->full_match(value);
        if (!match) {
            const bool steps = match.error().code == LinearRegexErrorCode::step_limit;
            invalid_pattern(pattern.field, steps ? "linear regex step budget exceeded" : "linear regex match failed",
                            RegexError{RegexErrorCode::engine_error, match.error().offset, true}, "match");
        }
        return match->has_value();
    }
    auto match = pattern.search ? pattern.compiled->search(*input_tv)
                                : pattern.compiled->full_match(*input_tv);
    if (!match.has_value()) {
        const string reason = "regex match failed (" +
                              string(regex_error_code_name(match.error().code)) + ")";
        invalid_pattern(pattern.field, reason, match.error(), "match");
    }
    return match->has_value();
}

Strings filter_config_values(const Strings& values, const Json& includes,
                             const Json& excludes, const string& field) {
    const auto include_patterns = parse_pattern_array(includes, child_field(field, "includes"));
    const auto exclude_patterns = parse_pattern_array(excludes, child_field(field, "excludes"));

    Strings result;
    result.reserve(values.size());
    std::unordered_set<std::string_view> seen;
    seen.reserve(values.size());

    for (const string& val : values) {
        if (!seen.insert(std::string_view(val)).second) {
            continue;
        }

        bool included = include_patterns.empty();
        for (const ConfigPattern& pat : include_patterns) {
            if (config_pattern_matches(pat, val)) {
                included = true;
                break;
            }
        }
        if (!included) {
            continue;
        }

        bool excluded = false;
        for (const ConfigPattern& pat : exclude_patterns) {
            if (config_pattern_matches(pat, val)) {
                excluded = true;
                break;
            }
        }
        if (!excluded) {
            result.push_back(val);
        }
    }
    return result;
}

} // namespace cx
