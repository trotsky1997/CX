// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/semantic_entities.hpp>
#include <cassert>
#include <stdexcept>

using namespace cx::analyzer;

int main() {
    Json report{{"format", "cxc.editor-facts.v1"}, {"unit", "unit-a"},
        {"entities", Json::array({
            {{"id", 1}, {"name", "f"}, {"kind", "function"}, {"type", 7},
             {"declaration", {{"file", "a.cpp"}, {"line", 2}}}},
            {{"id", 2}, {"name", "f"}, {"kind", "function"}},
            {{"id", "1"}, {"name", "g"}}
        })},
        {"types", Json::array({{{"id", 7}, {"kind", "function"}, {"cppSpelling", "int()"}},
                               {{"id", 8}, {"kind", "integer"}, {"cppSpelling", "int"}}})},
        {"occurrences", Json::array({
            {{"entity", 1}, {"kind", "declaration"}, {"range", {{"file", "a.cpp"}, {"beginByte", 4}, {"endByte", 5}}}},
            {{"entity", 2}, {"kind", "reference"}},
            {{"name", "f"}, {"kind", "reference"}},
            {{"entityId", "1"}, {"kind", "reference"}}
        })},
        {"observations", Json::array({
            {{"entity", 1}, {"computed", 8}, {"expected", 99},
             {"callContext", {{"returnType", 8}, {"parameters", Json::array({{{"type", 8}}})}}}},
            {{"name", "f"}, {"computed", 8}}
        })}};

    auto by_name = semantic_entities_by_name(report, "f");
    assert(by_name.at("status") == "ambiguous" && by_name.at("ambiguous") == true);
    assert(by_name.at("matches").size() == 2);
    auto by_id = semantic_entities_by_id(report, 1);
    assert(by_id.at("status") == "available" && by_id.at("unit") == "unit-a");
    const auto& match = by_id.at("matches")[0];
    assert(match.at("record").at("declaration").at("line") == 2);
    assert(match.at("typeReferences")[0].at("record").at("cppSpelling") == "int()");
    assert(match.at("occurrences").size() == 1);
    assert(match.at("observations").size() == 1);
    const auto& refs = match.at("observations")[0].at("typeReferences");
    assert(refs.size() == 4 && refs[1].at("record").is_null());
    assert(refs[3].at("field") == "callContext.parameters[0].type");
    assert(semantic_entities_by_id(report, "1").at("matches")[0].at("record").at("name") == "g");
    assert(semantic_entities_by_name(report, "F").at("status") == "not-found");
    assert(semantic_entities_by_id(report, 99).at("matches").empty());
    report["entities"][0]["name"] = "changed";
    report["types"][0]["cppSpelling"] = "changed";
    assert(match.at("record").at("name") == "f");
    assert(match.at("typeReferences")[0].at("record").at("cppSpelling") == "int()");
    report["entities"].push_back({{"id", 1}, {"name", "duplicate"}});
    bool duplicate = false;
    try { (void)semantic_entities_by_id(report, 1); }
    catch (const std::invalid_argument&) { duplicate = true; }
    assert(duplicate);
}
