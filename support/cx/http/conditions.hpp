#pragma once
// SPDX-License-Identifier: Apache-2.0

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::http {

struct EntityTag {
    std::string opaque;
    bool weak = false;
};

enum class ConditionError { none, invalid_syntax, too_large, too_many_tags };

template<class T>
struct ConditionParse {
    std::optional<T> value;
    ConditionError error = ConditionError::none;
    explicit operator bool() const noexcept { return value.has_value(); }
};

struct EntityTagList {
    bool wildcard = false;
    std::vector<EntityTag> tags;
};

inline constexpr std::size_t max_condition_bytes = 8192;
inline constexpr std::size_t max_entity_tags = 128;

ConditionParse<EntityTag> parse_entity_tag(std::string_view value);
ConditionParse<EntityTagList> parse_entity_tag_list(std::string_view value);
bool strong_entity_tag_match(const EntityTag& a, const EntityTag& b) noexcept;
bool weak_entity_tag_match(const EntityTag& a, const EntityTag& b) noexcept;
bool if_range_entity_tag_matches(std::string_view value, const EntityTag& current);

enum class ConditionalStatus { proceed, not_modified, precondition_failed, invalid_condition };
ConditionalStatus evaluate_conditions(std::string_view method,
                                      std::optional<std::string_view> if_match,
                                      std::optional<std::string_view> if_none_match,
                                      const EntityTag& current);

} // namespace cx::http
