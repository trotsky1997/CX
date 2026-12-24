// SPDX-License-Identifier: Apache-2.0
#include "conditions.hpp"

namespace cx::http {
namespace {
constexpr bool ows(char c) noexcept { return c == ' ' || c == '\t'; }
void skip_ows(std::string_view s, std::size_t& i) noexcept {
    while (i < s.size() && ows(s[i])) ++i;
}
bool valid_opaque_char(unsigned char c) noexcept {
    return c == 0x21 || (c >= 0x23 && c <= 0x7e) || c >= 0x80;
}
ConditionParse<EntityTag> parse_one(std::string_view s, std::size_t& i) {
    EntityTag tag;
    if (s.substr(i, 2) == "W/") { tag.weak = true; i += 2; }
    if (i >= s.size() || s[i++] != '"') return {{}, ConditionError::invalid_syntax};
    const auto begin = i;
    while (i < s.size() && s[i] != '"') {
        if (!valid_opaque_char(static_cast<unsigned char>(s[i])))
            return {{}, ConditionError::invalid_syntax};
        ++i;
    }
    if (i == s.size()) return {{}, ConditionError::invalid_syntax};
    tag.opaque.assign(s.substr(begin, i - begin));
    ++i;
    return {std::move(tag), ConditionError::none};
}
}

ConditionParse<EntityTag> parse_entity_tag(std::string_view value) {
    if (value.size() > max_condition_bytes) return {{}, ConditionError::too_large};
    std::size_t i = 0;
    skip_ows(value, i);
    auto tag = parse_one(value, i);
    if (!tag) return tag;
    skip_ows(value, i);
    if (i != value.size()) return {{}, ConditionError::invalid_syntax};
    return tag;
}

ConditionParse<EntityTagList> parse_entity_tag_list(std::string_view value) {
    if (value.size() > max_condition_bytes) return {{}, ConditionError::too_large};
    std::size_t i = 0;
    skip_ows(value, i);
    EntityTagList list;
    if (i < value.size() && value[i] == '*') {
        ++i;
        skip_ows(value, i);
        if (i != value.size()) return {{}, ConditionError::invalid_syntax};
        list.wildcard = true;
        return {std::move(list), ConditionError::none};
    }
    while (i < value.size()) {
        if (list.tags.size() == max_entity_tags) return {{}, ConditionError::too_many_tags};
        auto tag = parse_one(value, i);
        if (!tag) return {{}, tag.error};
        list.tags.push_back(std::move(*tag.value));
        skip_ows(value, i);
        if (i == value.size()) break;
        if (value[i++] != ',') return {{}, ConditionError::invalid_syntax};
        skip_ows(value, i);
        if (i == value.size()) return {{}, ConditionError::invalid_syntax};
    }
    if (list.tags.empty()) return {{}, ConditionError::invalid_syntax};
    return {std::move(list), ConditionError::none};
}

bool strong_entity_tag_match(const EntityTag& a, const EntityTag& b) noexcept {
    return !a.weak && !b.weak && a.opaque == b.opaque;
}
bool weak_entity_tag_match(const EntityTag& a, const EntityTag& b) noexcept {
    return a.opaque == b.opaque;
}
bool if_range_entity_tag_matches(std::string_view value, const EntityTag& current) {
    auto parsed = parse_entity_tag(value);
    return parsed && strong_entity_tag_match(*parsed.value, current);
}

ConditionalStatus evaluate_conditions(std::string_view method,
                                      std::optional<std::string_view> if_match,
                                      std::optional<std::string_view> if_none_match,
                                      const EntityTag& current) {
    if (if_match) {
        auto parsed = parse_entity_tag_list(*if_match);
        if (!parsed) return ConditionalStatus::invalid_condition;
        bool matched = parsed.value->wildcard;
        for (const auto& tag : parsed.value->tags)
            matched = matched || strong_entity_tag_match(tag, current);
        if (!matched) return ConditionalStatus::precondition_failed;
    }
    if (if_none_match) {
        auto parsed = parse_entity_tag_list(*if_none_match);
        if (!parsed) return ConditionalStatus::invalid_condition;
        bool matched = parsed.value->wildcard;
        for (const auto& tag : parsed.value->tags)
            matched = matched || weak_entity_tag_match(tag, current);
        if (matched) return method == "GET" || method == "HEAD"
            ? ConditionalStatus::not_modified : ConditionalStatus::precondition_failed;
    }
    return ConditionalStatus::proceed;
}
} // namespace cx::http
