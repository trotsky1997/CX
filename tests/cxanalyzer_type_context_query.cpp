// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/type_context_query.hpp>
#include <cassert>
#include <stdexcept>

using namespace cx::analyzer;
using Json = nlohmann::json;

int main() {
    Json report{{"format", "cxc.editor-facts.v1"}, {"columnUnit", "byte"},
        {"unit", "unit-a"}, {"snapshot", 7},
        {"types", Json::array({
            {{"id", 1}, {"kind", "integer"}, {"spelling", "int"}, {"qualifiers", "const"}},
            {{"id", 2}, {"kind", "pointer"}, {"spelling", "int *"}, {"element", 1}},
            {{"id", 3}, {"kind", "function"}, {"spelling", "int *(int)"},
             {"element", 2}, {"parameters", Json::array({1, 99, 3})}},
            {{"id", 4}, {"kind", "integer"}, {"spelling", "int"}}
        })},
        {"observations", Json::array({
            {{"file", "a.cpp"}, {"line", 2}, {"column", 4}, {"computed", 2},
             {"declared", 1}, {"expected", 4}, {"expectedContext", "initializer"},
             {"callContext", {{"returnType", 2}, {"parameters", Json::array({{{"type", 1}}})}}}},
            {{"extent", "byte-range"}, {"range", {{"file", "a.cpp"}, {"beginByte", 10}, {"endByte", 13}}},
             {"computed", 3}},
            {{"file", "b.cpp"}, {"line", 2}, {"column", 4}, {"computed", 99}}
        })},
        {"typeShapeQueries", Json::array({{{"typeId", 3}, {"kind", "compiler-query"}}})}};
    auto point = type_context_query(report, {{"source", "a.cpp"}, {"line", 2}, {"column", 4}});
    assert(point.at("observations").size() == 1);
    const auto& types = point.at("observations")[0].at("types");
    assert(types.size() == 5);
    assert(types[0].at("record").at("element") == 1);
    assert(types[2].at("id") == 4 && types[2].at("record").at("spelling") == "int");
    assert(types[3].at("role") == "call-return");
    assert(types[4].at("role") == "call-parameter" && types[4].at("position") == 0);
    assert(point.at("typeShapeQueries").empty());
    auto range = type_context_query(report, {{"source", "a.cpp"}, {"beginByte", 10}, {"endByte", 13}});
    assert(range.at("observations").size() == 1);
    assert(range.at("observations")[0].at("observation").at("range").at("endByte") == 13);
    assert(type_context_query(report, {{"source", "a.cpp"}, {"beginByte", 11}, {"endByte", 13}})
        .at("observations").empty());
    auto all = type_context_query(report, Json::object());
    assert(all.at("typeShapeQueries").size() == 1);
    assert(all.at("observations")[2].at("types")[0].at("status") == "unknown");
    bool cycle = false, unknown = false;
    for (const auto& node : all.at("nodes")) {
        for (const auto& edge : node.at("edges")) {
            cycle |= edge.at("status") == "cycle";
            unknown |= edge.at("status") == "unknown";
        }
    }
    assert(cycle && unknown);
    auto bounded = type_context_query(report, Json::object(), 1);
    assert(bounded.at("truncated") == true && bounded.at("observations").size() == 1);
    assert(type_context_query(report, Json::object(), 0).at("truncated") == true);
    auto missing = type_context_query(report, {{"typeId", 77}});
    assert(missing.at("issues")[0].at("status") == "unknown-type");
    auto other = report;
    other["unit"] = "unit-b";
    other["types"][0]["spelling"] = "long";
    auto local = type_context_query(other, {{"typeId", 1}});
    assert(local.at("unit") == "unit-b");
    assert(local.at("nodes")[0].at("record").at("spelling") == "long");
    assert(point.at("unit") == "unit-a");
    bool duplicate = false;
    report["types"].push_back({{"id", 1}});
    try { (void)type_context_query(report, Json::object()); }
    catch (const std::invalid_argument&) { duplicate = true; }
    assert(duplicate);
}
