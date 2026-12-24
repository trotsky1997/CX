// SPDX-License-Identifier: Apache-2.0
#include "config_pattern_explain.hpp"

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {
namespace {

string child(const string& field, const string& key) {
    return field.empty() ? key : field + "." + key;
}

[[noreturn]] void invalid(const string& field, const string& reason) {
    throw ConfigPatternError(field, reason);
}

std::vector<string> segments(const string& value) {
    std::vector<string> parts;
    std::size_t start = 0;
    while (start < value.size()) {
        const auto end = value.find('/', start);
        parts.push_back(value.substr(start, end == string::npos ? end : end - start));
        if (end == string::npos) break;
        start = end + 1;
    }
    return parts;
}

// Match one path component. '*' matches zero or more bytes and '?' one byte.
bool component_matches(const string& pattern, const string& value) {
    std::vector<unsigned char> previous(value.size() + 1, 0), next(value.size() + 1, 0);
    previous[0] = 1;
    for (const char token : pattern) {
        std::fill(next.begin(), next.end(), 0);
        if (token == '*') {
            next[0] = previous[0];
            for (std::size_t j = 1; j <= value.size(); ++j)
                next[j] = previous[j] || next[j - 1];
        } else {
            for (std::size_t j = 1; j <= value.size(); ++j)
                next[j] = previous[j - 1] && (token == '?' || token == value[j - 1]);
        }
        previous.swap(next);
    }
    return previous[value.size()] != 0;
}

// A complete '**' component matches zero or more path components. Other
// components cannot cross a separator. A leading slash must match explicitly.
bool glob_matches(const string& pattern, const string& path) {
    const bool pattern_root = !pattern.empty() && pattern.front() == '/';
    const bool path_root = !path.empty() && path.front() == '/';
    if (pattern_root != path_root) return false;
    const auto pat = segments(pattern_root ? pattern.substr(1) : pattern);
    const auto val = segments(path_root ? path.substr(1) : path);
    std::vector<unsigned char> previous(val.size() + 1, 0), next(val.size() + 1, 0);
    previous[0] = 1;
    for (const auto& part : pat) {
        std::fill(next.begin(), next.end(), 0);
        if (part == "**") {
            next[0] = previous[0];
            for (std::size_t j = 1; j <= val.size(); ++j)
                next[j] = previous[j] || next[j - 1];
        } else {
            for (std::size_t j = 1; j <= val.size(); ++j)
                next[j] = previous[j - 1] && component_matches(part, val[j - 1]);
        }
        previous.swap(next);
    }
    return previous[val.size()] != 0;
}

struct ParsedRule {
    ConfigPathRuleMatch info;
    string glob;
    ConfigPattern compiled;
};

ParsedRule parse_rule(const Json& value, std::size_t index, const string& field) {
    const string base = field + "[" + std::to_string(index) + "]";
    if (!value.is_object()) invalid(base, "expected object");
    for (const auto& entry : value.items()) {
        const auto& key = entry.key();
        if (key != "selector" && key != "action" && key != "mode" && key != "pattern")
            invalid(child(base, key), "unknown key");
    }
    for (const char* key : {"selector", "action", "mode"}) {
        if (!value.contains(key)) invalid(child(base, key), "missing required key");
        if (!value.at(key).is_string()) invalid(child(base, key), "expected string");
    }
    if (!value.contains("pattern")) invalid(child(base, "pattern"), "missing required key");

    ParsedRule rule;
    rule.info.index = index;
    rule.info.field = child(base, "pattern");
    rule.info.selector = value.at("selector").get<string>();
    const auto action = value.at("action").get<string>();
    if (action == "include") rule.info.action = ConfigPathRuleAction::include;
    else if (action == "exclude") rule.info.action = ConfigPathRuleAction::exclude;
    else invalid(child(base, "action"), "expected 'include' or 'exclude'");

    const auto mode = value.at("mode").get<string>();
    const Json& pattern = value.at("pattern");
    rule.info.pattern = pattern;
    if (mode == "regex") {
        rule.info.mode = ConfigPathPatternMode::regex;
        const Json regex = pattern.is_string() ? Json{{"regex", pattern}} : pattern;
        rule.compiled = parse_config_pattern(regex, rule.info.field);
    } else if (mode == "literal" || mode == "glob") {
        if (!pattern.is_string()) invalid(rule.info.field, "expected string");
        rule.info.mode = mode == "glob" ? ConfigPathPatternMode::glob : ConfigPathPatternMode::literal;
        const auto normalized = normalize_config_pattern_path(pattern.get<string>());
        if (rule.info.mode == ConfigPathPatternMode::glob) rule.glob = normalized;
        else rule.compiled = parse_config_pattern(Json(normalized), rule.info.field);
    } else {
        invalid(child(base, "mode"), "expected 'glob', 'literal' or 'regex'");
    }
    return rule;
}

} // namespace

string normalize_config_pattern_path(const string& path) {
    string input = path;
    std::replace(input.begin(), input.end(), '\\', '/');
    const bool rooted = !input.empty() && input.front() == '/';
    std::vector<string> parts;
    std::size_t start = 0;
    while (start < input.size()) {
        const auto end = input.find('/', start);
        const auto part = input.substr(start, end == string::npos ? end : end - start);
        if (!part.empty() && part != ".") {
            if (part == "..") {
                if (!parts.empty() && parts.back() != ".." &&
                    !(parts.size() == 1 && parts.back().size() == 2 && parts.back()[1] == ':')) {
                    parts.pop_back();
                } else if (!rooted) {
                    parts.push_back(part);
                }
            } else {
                parts.push_back(part);
            }
        }
        if (end == string::npos) break;
        start = end + 1;
    }
    string result = rooted ? "/" : "";
    for (const auto& part : parts) {
        if (!result.empty() && result.back() != '/') result += '/';
        result += part;
    }
    return result;
}

ConfigPathPatternExplanation explain_config_path_patterns(
    const string& selector, const string& path, const Json& rules, const string& field) {
    if (!rules.is_array()) invalid(field, "expected array");
    std::vector<ParsedRule> parsed;
    parsed.reserve(rules.size());
    for (std::size_t i = 0; i < rules.size(); ++i)
        parsed.push_back(parse_rule(rules[i], i, field));

    ConfigPathPatternExplanation result;
    result.selector = selector;
    result.normalized_path = normalize_config_pattern_path(path);
    for (const auto& rule : parsed) {
        if (rule.info.selector != selector) continue;
        const bool include = rule.info.action == ConfigPathRuleAction::include;
        if (include) result.has_includes = true;
        auto& first = include ? result.first_include : result.first_exclude;
        if (first) continue;
        const bool matched = rule.info.mode == ConfigPathPatternMode::glob
            ? glob_matches(rule.glob, result.normalized_path)
            : config_pattern_matches(rule.compiled, result.normalized_path);
        if (matched) first = rule.info;
    }
    result.included = (!result.has_includes || result.first_include.has_value()) &&
                      !result.first_exclude.has_value();
    return result;
}


Json explain_native_config_path(const Json& native, const string& selector, const string& candidate) {
    if (!native.is_object()) throw ConfigPatternError("native","expected table");
    if (selector != "sources" && selector != "sourcesRelease")
        throw ConfigPatternError("native."+selector,"unsupported source selector");
    string key=selector;
    if (key=="sourcesRelease" && !native.contains(key)) key="sources";
    const string normalized=normalize_config_pattern_path(candidate);
    auto read_matches=[&](const string& field) {
        Json matches=Json::array();
        if (!native.contains(field)) return matches;
        const auto& entries=native.at(field);
        if (!entries.is_array()) throw ConfigPatternError("native."+field,"expected array");
        for(std::size_t i=0;i<entries.size();++i) {
            const auto field_path="native."+field+"["+std::to_string(i)+"]";
            const auto pattern=parse_config_pattern(entries[i],field_path);
            const auto test=pattern.kind==ConfigPatternKind::literal
                ? normalize_config_pattern_path(pattern.value)==normalized
                : config_pattern_matches(pattern,normalized);
            if(test) matches.push_back(Json{{"fieldPath",field_path},{"pattern",entries[i]},
                {"mode",pattern.kind==ConfigPatternKind::literal?"literal":"regex"}});
        }
        return matches;
    };
    const Json includes=read_matches(key),excludes=read_matches("exclude");
    const bool configured=native.contains(key);
    return Json{{"schema","cx-native-pattern-explanation/1"},{"selector",selector},
        {"effectiveField","native."+key},{"path",normalized},{"selectorPresent",configured},
        {"selected",configured&&!includes.empty()&&excludes.empty()},
        {"includeMatches",includes},{"excludeMatches",excludes}};
}
} // namespace cx
