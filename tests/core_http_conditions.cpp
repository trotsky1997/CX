// SPDX-License-Identifier: Apache-2.0
#include "cx/http/conditions.hpp"
#include <cassert>
#include <string>

using namespace cx::http;

int main() {
    const EntityTag current{"a,b", false};
    auto list = parse_entity_tag_list("W/\"old\", \"a,b\"");
    assert(list && list.value->tags.size() == 2);
    assert(list.value->tags[1].opaque == "a,b");
    assert(strong_entity_tag_match(current, *list.value->tags.data() + 1));
    auto weak = parse_entity_tag("W/\"a,b\"");
    assert(weak && weak.value->weak);
    assert(!strong_entity_tag_match(*weak.value, current));
    assert(weak_entity_tag_match(*weak.value, current));
    auto wildcard = parse_entity_tag_list(" * \t");
    assert(wildcard && wildcard.value->wildcard);
    assert(!parse_entity_tag_list("\"unfinished"));
    assert(!parse_entity_tag_list("\"x\","));
    assert(evaluate_conditions("GET", {}, std::string_view("W/\"a,b\""), current) == ConditionalStatus::not_modified);
    assert(evaluate_conditions("PUT", {}, std::string_view("\"a,b\""), current) == ConditionalStatus::precondition_failed);
    assert(evaluate_conditions("GET", std::string_view("W/\"a,b\""), {}, current) == ConditionalStatus::precondition_failed);
    assert(evaluate_conditions("GET", std::string_view("*"), {}, current) == ConditionalStatus::proceed);
    assert(if_range_entity_tag_matches("\"a,b\"", current));
    assert(!if_range_entity_tag_matches("W/\"a,b\"", current));
    std::string oversized(max_condition_bytes + 1, 'x');
    assert(parse_entity_tag_list(oversized).error == ConditionError::too_large);
}
