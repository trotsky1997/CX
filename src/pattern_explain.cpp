// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {
namespace {
struct ExplainRule {
    ConfigPattern pattern;
    std::string field_path;
    std::size_t ordinal{};
};

std::vector<ExplainRule> read_rules(const Json& specification,
                                    std::string_view key) {
    const std::string field(key);
    const auto it = specification.find(field);
    if (it == specification.end()) {
        return {};
    }
    if (!it->is_array()) {
        fail("invalid-pattern-specification", field + " must be an array");
    }

    std::vector<ExplainRule> rules;
    rules.reserve(it->size());
    for (std::size_t i = 0; i < it->size(); ++i) {
        const std::string field_path = field + "[" + std::to_string(i) + "]";
        rules.push_back(ExplainRule{
            parse_config_pattern((*it)[i], field_path), field_path, i});
    }
    return rules;
}

bool rule_matches(const ExplainRule& rule, std::string_view candidate) {
    return config_pattern_matches(rule.pattern, std::string(candidate));
}

Json rule_fact(const ExplainRule& rule) {
    const char* kind = rule.pattern.kind == ConfigPatternKind::literal
                           ? "literal"
                           : "regex";
    return Json{{"ordinal", rule.ordinal},
                {"kind", kind},
                {"search", rule.pattern.search},
                {"value", rule.pattern.value},
                {"fieldPath", rule.field_path}};
}

Json matched_rules(const std::vector<ExplainRule>& rules,
                   std::string_view candidate) {
    Json result = Json::array();
    for (const auto& rule : rules) {
        if (rule_matches(rule, candidate)) {
            result.push_back(rule_fact(rule));
        }
    }
    return result;
}

std::size_t validate_max_results(const Json& specification) {
    const auto it = specification.find("maxResults");
    if (it == specification.end()) {
        return std::numeric_limits<std::size_t>::max();
    }
    if (!it->is_number_integer()) {
        fail("invalid-pattern-specification",
             "maxResults must be a non-negative integer");
    }
    const auto value = it->get<std::int64_t>();
    if (value < 0 || static_cast<std::uint64_t>(value) >
                         std::numeric_limits<std::size_t>::max()) {
        fail("invalid-pattern-specification",
             "maxResults must be a non-negative integer");
    }
    return static_cast<std::size_t>(value);
}
} // namespace

Json explain_patterns(const Json& specification, const Strings& candidates) {
    if (!specification.is_object()) {
        fail("invalid-pattern-specification", "specification must be an object");
    }

    const auto include_rules = read_rules(specification, "include");
    const auto exclude_rules = read_rules(specification, "exclude");
    const std::size_t limit = validate_max_results(specification);

    Json entries = Json::array();
    std::size_t selected_count = 0;
    std::size_t omitted_count = 0;

    for (const auto& candidate : candidates) {
        const Json include_matches = matched_rules(include_rules, candidate);
        const Json exclude_matches = matched_rules(exclude_rules, candidate);
        const bool included = include_rules.empty() || !include_matches.empty();
        const bool selected = included && exclude_matches.empty();
        if (selected) {
            ++selected_count;
        }

        if (entries.size() < limit) {
            entries.push_back(Json{{"candidate", candidate},
                                   {"selected", selected},
                                   {"includeMatches", include_matches},
                                   {"excludeMatches", exclude_matches}});
        } else {
            ++omitted_count;
        }
    }

    return Json{{"schema", "cx-pattern-explanation/1"},
                {"candidates", std::move(entries)},
                {"candidateCount", candidates.size()},
                {"selectedCount", selected_count},
                {"omittedCount", omitted_count},
                {"truncated", omitted_count != 0},
                {"semantics", Json{{"literal", "exact byte-string equality"},
                                    {"regex", "cx::Regex ECMAScript or explicit cx::LinearRegex bounded byte subset; shared mode and flags"},
                                    {"regexOffsets", "byte offsets; Unicode code-point offsets are not guaranteed"},
                                    {"regexCancellation", "engine=linear supports max-steps; ECMAScript has no hard execution-time guarantee"},
                                    {"ordering", "candidate input order is preserved, including duplicates"},
                                    {"selection", "empty include selects by default; any matching exclude vetoes"}}}};
}
} // namespace cx
