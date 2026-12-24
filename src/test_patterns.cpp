// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cx {
namespace {

[[noreturn]] void invalid_test_pattern_rules(const string& message) {
    fail("invalid_test_pattern_rules", message);
}

bool has_field(const Json& record, const string& field) {
    return record.is_object() && record.contains(field) && !record.at(field).is_null();
}

bool matches_value(const ConfigPattern& pattern, const Json& value, const string& field) {
    if (field == "tag") {
        if (!value.is_array()) return false;
        for (const auto& tag : value) {
            if (tag.is_string() && config_pattern_matches(pattern, tag.get<string>())) return true;
        }
        return false;
    }
    if (!value.is_string()) return false;
    return config_pattern_matches(pattern, value.get<string>());
}

bool matches_any(const Strings& fields,
                 const std::vector<ConfigPattern>& patterns,
                 const Json& record) {
    for (const auto& pattern : patterns) {
        for (const auto& field : fields) {
            if (has_field(record, field) && matches_value(pattern, record.at(field), field)) return true;
        }
    }
    return false;
}

std::vector<ConfigPattern> read_patterns(const Json& rules, const char* key) {
    const auto& value = rules.at(key);
    if (!value.is_array()) invalid_test_pattern_rules(string(key) + " must be an array");
    std::vector<ConfigPattern> result;
    result.reserve(value.size());
    for (const auto& item : value) {
        try {
            result.emplace_back(parse_config_pattern(item, key));
        } catch (const std::exception&) {
            // Do not echo a pattern: it may contain secret or sensitive data.
            invalid_test_pattern_rules(string(key) + " contains an invalid configuration pattern");
        }
    }
    return result;
}

} // namespace

Json select_test_patterns(const Json& cases, const Json& rules) {
    constexpr std::size_t input_limit = 100000;
    if (!cases.is_array()) invalid_test_pattern_rules("cases must be an array");
    if (cases.size() > input_limit) invalid_test_pattern_rules("cases exceeds the input limit");
    if (!rules.is_object()) invalid_test_pattern_rules("rules must be an object");

    const auto include = read_patterns(rules, "include");
    const auto exclude = read_patterns(rules, "exclude");

    string field = "id";
    if (rules.contains("field")) {
        if (!rules.at("field").is_string()) invalid_test_pattern_rules("field must be a string");
        field = rules.at("field").get<string>();
    }
    if (field != "id" && field != "name" && field != "package" && field != "file" && field != "tag") {
        invalid_test_pattern_rules("field must be id, name, package, file, or tag");
    }

    std::size_t max_results = 0;
    if (rules.contains("maxResults")) {
        const auto& limit = rules.at("maxResults");
        if (!limit.is_number_unsigned() && !limit.is_number_integer()) {
            invalid_test_pattern_rules("maxResults must be a non-negative integer");
        }
        if (limit.is_number_integer() && limit.get<std::int64_t>() < 0) {
            invalid_test_pattern_rules("maxResults must be a non-negative integer");
        }
        if (limit.is_number_unsigned()) {
            const auto n = limit.get<std::uint64_t>();
            if (n > input_limit) invalid_test_pattern_rules("maxResults exceeds the input limit");
            max_results = static_cast<std::size_t>(n);
        } else {
            const auto n = limit.get<std::int64_t>();
            if (static_cast<std::uint64_t>(n) > input_limit) invalid_test_pattern_rules("maxResults exceeds the input limit");
            max_results = static_cast<std::size_t>(n);
        }
    }

    const Strings fields = field == "tag" ? Strings{"tag"} : Strings{field};
    std::unordered_set<string> ids;
    ids.reserve(cases.size());
    Json selected = Json::array();
    std::size_t excluded_count = 0;
    std::size_t selected_total = 0;

    for (const auto& record : cases) {
        if (!record.is_object() || !record.contains("id") || !record.at("id").is_string()) {
            invalid_test_pattern_rules("each case must be an object with a string id");
        }
        const string id = record.at("id").get<string>();
        if (!ids.emplace(id).second) invalid_test_pattern_rules("duplicate case id");

        const bool included = include.empty() || matches_any(fields, include, record);
        if (!included) continue;
        if (matches_any(fields, exclude, record)) {
            ++excluded_count;
            continue;
        }
        ++selected_total;
        if (max_results == 0 || selected.size() < max_results) selected.push_back(record);
    }

    return Json{
        {"schema", "cx-test-pattern-selection/1"},
        {"selected", std::move(selected)},
        {"excluded", excluded_count},
        {"total", cases.size()},
        {"selectedTotal", selected_total},
        {"truncated", selected.size() < selected_total},
        {"selectionOnly", true}
    };
}

} // namespace cx
