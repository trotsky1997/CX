// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <forward_list>
#include <iostream>
#include <optional>
using namespace cx::model;
struct Record {
    std::forward_list<std::optional<int>> items;
    static constexpr auto cx_fields() { return fields(field<&Record::items>("items").length(2,4)); }
};
int main() {
    auto model = validate_json<Record>(R"({"items":[1,null,1]})");
    const std::forward_list<std::optional<int>> expected{1,std::nullopt,1};
    assert(model && model->items == expected);
    model->items.push_front(8);
    assert(dump_json(*model).value() == R"({"items":[8,1,null,1]})");
    auto invalid = validate_json<Record>(R"({"items":[1,"bad",2]})");
    assert(!invalid && invalid.error().errors[0].type == "int_type");
    assert(invalid.error().errors[0].loc == location({std::string("items"),std::size_t(1)}));
    auto short_ = validate_json<Record>(R"({"items":[1]})");
    assert(!short_ && short_.error().errors[0].type == "too_short");
    model->items.push_front(9);
    auto long_ = dump_json(*model);
    assert(!long_ && long_.error().errors[0].type == "too_long");
    std::forward_list<int> two{1,2};
    auto limit = dump_json(two, {.max_items=1});
    assert(!limit && limit.error().errors[0].type == "collection_limit");
    assert(dump_json(two, {.max_items=2}).value() == "[1,2]");
    assert(!validate_json<std::forward_list<int>>("[1,2]", {.max_items=1}));
    assert(dump_json(std::forward_list<int>{}, {.max_items=0}).value() == "[]");
    auto schema_ = schema<Record>();
    const auto& item = schema_.as<cx::json::object>().at("properties")
        .as<cx::json::object>().at("items").as<cx::json::object>();
    assert(item.at("type").string() == "array" && item.contains("minItems") && item.contains("maxItems"));
    assert(item.at("items").as<cx::json::object>().contains("anyOf"));
    std::cout << "PASS forward_list typed JSON order, nullable, schema, paths and exact collection limits\n";
}
