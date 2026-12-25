// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <iostream>
#include <list>
#include <optional>
#include <vector>
#include <array>
using namespace cx::model;
struct ListRecord {
    std::list<std::optional<int>> entries;
    static constexpr auto cx_fields() {
        return fields(field<&ListRecord::entries>("entries").length(1, 4));
    }
};
int main() {
    auto input = validate_json<ListRecord>(R"({"entries":[1,null,1]})");
    const std::list<std::optional<int>> expected{1, std::nullopt, 1};
    assert(input && input->entries == expected);
    input->entries.push_front(8);
    auto output = dump_json(*input);
    assert(output && *output == R"({"entries":[8,1,null,1]})");
    auto bad = validate_json<ListRecord>(R"({"entries":[1,"bad"]})");
    assert(!bad && bad.error().errors[0].type == "int_type");
    assert(bad.error().errors[0].loc == location({std::string("entries"),std::size_t(1)}));
    auto missing = validate_json<ListRecord>(R"({"entries":[]})");
    assert(!missing && missing.error().errors[0].type == "too_short");
    input->entries.push_back(7);
    auto too_long = dump_json(*input);
    assert(!too_long && too_long.error().errors[0].type == "too_long");
    auto limited = validate_json<std::list<int>>("[1,2]", {.max_items=1});
    assert(!limited && limited.error().errors[0].type == "collection_limit");
    assert(!dump_json(std::list<int>{1,2}, {.max_items=1}));
    auto doc = schema<ListRecord>();
    const auto& seq = doc.as<cx::json::impl::object>().at("properties")
        .as<cx::json::impl::object>().at("entries").as<cx::json::impl::object>();
    assert(seq.at("type").string() == "array" && seq.contains("minItems") && seq.contains("maxItems"));
    assert(seq.at("items").as<cx::json::impl::object>().contains("anyOf"));
    assert(dump_json(std::vector<bool>{true,false,true}).value() == "[true,false,true]");
    assert((dump_json(std::array<int,2>{7,8}).value() == "[7,8]"));
    std::cout << "PASS list typed JSON iteration order, schema, errors and vector/array compatibility\n";
}
