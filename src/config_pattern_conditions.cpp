// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"

#include <cstddef>
#include <stdexcept>
#include <string>

namespace cx {
namespace {
constexpr std::size_t max_predicates = 256;
constexpr std::size_t max_depth = 16;

bool field_matches(const Json& values, const Json& predicate) {
    const auto field = predicate.find("field");
    const auto pattern_json = predicate.find("pattern");
    if (field == predicate.end() || !field->is_string() ||
        pattern_json == predicate.end()) {
        throw std::invalid_argument("configuration predicate requires string field and pattern");
    }

    const auto name = field->get<std::string>();
    const Json* current = &values;
    std::size_t start = 0;
    while (true) {
        const auto dot = name.find('.', start);
        const auto key = name.substr(start, dot == std::string::npos ? dot : dot - start);
        if (key.empty() || !current->is_object()) return false;
        const auto it = current->find(key);
        if (it == current->end()) return false;
        current = &*it;
        if (dot == std::string::npos) break;
        start = dot + 1;
    }

    const auto pattern = parse_config_pattern(*pattern_json, name);
    if (current->is_string())
        return config_pattern_matches(pattern, current->get<std::string>());
    if (current->is_array()) {
        for (const auto& item : *current) {
            if (!item.is_string())
                throw std::invalid_argument("configuration field arrays must contain only strings");
            if (config_pattern_matches(pattern, item.get<std::string>())) return true;
        }
        return false;
    }
    throw std::invalid_argument("configuration field must be a string or array of strings");
}

bool group_matches(const Json& group, const Json& values, std::size_t& count,
                   std::size_t depth, bool all) {
    if (depth > max_depth) throw std::invalid_argument("configuration predicates are too deeply nested");
    if (!group.is_array()) throw std::invalid_argument("configuration predicate groups must be arrays");
    if (group.size() > max_predicates - count)
        throw std::invalid_argument("too many configuration predicates");
    count += group.size();
    bool matched = all;
    for (const auto& predicate : group) {
        if (!predicate.is_object() || predicate.size() != 2 ||
            !predicate.contains("field") || !predicate.contains("pattern"))
            throw std::invalid_argument("each configuration predicate requires only field and pattern");
        const bool hit = field_matches(values, predicate);
        if (all && !hit) matched = false;
        if (!all && hit) matched = true;
    }
    return matched;
}
}

bool match_configuration_patterns(const Json& values, const Json& conditions) {
    if (!values.is_object()) throw std::invalid_argument("configuration values must be an object");
    if (!conditions.is_object()) throw std::invalid_argument("configuration conditions must be an object");
    for (const auto& [key, value] : conditions.items()) {
        (void)value;
        if (key != "all" && key != "any" && key != "none")
            throw std::invalid_argument("unknown configuration predicate group");
    }

    std::size_t count = 0;
    // Validate and evaluate every group in input order. Shape and pattern errors are
    // reported even when an earlier group already determines the result.
    bool all_ok = true, any_ok = true, none_ok = true;
    if (conditions.contains("all"))
        all_ok = group_matches(conditions.at("all"), values, count, 0, true);
    if (conditions.contains("any"))
        any_ok = group_matches(conditions.at("any"), values, count, 0, false);
    if (conditions.contains("none"))
        none_ok = !group_matches(conditions.at("none"), values, count, 0, false);
    return all_ok && any_ok && none_ok;
}
} // namespace cx
