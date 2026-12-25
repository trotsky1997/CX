// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <iostream>
#include <map>
#include <unordered_map>
using namespace cx::model;
using Ordered = std::map<std::u8string, int>;
using Unordered = std::unordered_map<std::u8string, int>;
int main() {
    std::string input = R"({"café":1,"😃":2})";
    auto ordered = validate_json<Ordered>(input);
    auto unordered = validate_json<Unordered>(input);
    assert(ordered && unordered);
    input.assign(input.size(), 'x');
    assert(ordered->at(u8"café") == 1 && unordered->at(u8"😃") == 2);
    auto first = dump_json(*ordered), second = dump_json(*unordered);
    assert(first && second && *first == *second);
    auto again = validate_json<Unordered>(*first);
    assert(again && *again == *unordered);
    auto invalid = validate_json<Ordered>(R"({"café":"bad"})");
    assert(!invalid && invalid.error().errors[0].type == "int_type");
    assert(invalid.error().errors[0].loc == location({std::string("café")}));
    std::u8string bad = u8"é";
    bad.push_back(char8_t{0xff});
    auto encoded_bad = dump_json(Ordered{{bad,1}});
    assert(!encoded_bad && encoded_bad.error().errors[0].type == "string_unicode");
    assert(encoded_bad.error().errors[0].offset == 2);
    assert(encoded_bad.error().errors[0].loc.empty());
    assert(!validate_json<Ordered>(*first, {.max_items=1}));
    assert(!dump_json(*unordered, {.max_items=1}));
    auto schema_ = schema<Ordered>();
    assert(schema_.at("type").string() == "object");
    assert(schema_.at("additionalProperties").at("type").string() == "integer");
    auto baseline = validate_json<std::map<std::string,int>>(*first);
    assert(baseline && dump_json(*baseline).value() == *first);
    std::cout << "PASS char8_t dictionary keys owning UTF-8 identity and ordinary JSON object schema\n";
}
