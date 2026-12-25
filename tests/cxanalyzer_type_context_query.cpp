// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/type_context_query.hpp>
#include <cassert>
#include <stdexcept>
#include <fstream>

using namespace cx::analyzer;
using Json = nlohmann::json;

int main(int argc, char** argv) {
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
    for (const auto& invalid : {Json{{"source", "a.cpp"}, {"line", 0}, {"column", 4}},
                                Json{{"source", "a.cpp"}, {"line", 2}, {"column", 0}}}) {
        bool rejected = false;
        try { (void)type_context_query(report, invalid); }
        catch (const std::invalid_argument&) { rejected = true; }
        assert(rejected);
    }
    auto unsupported = report;
    unsupported["columnUnit"] = "utf16";
    bool unsupported_point = false;
    try { (void)type_context_query(unsupported, {{"source", "a.cpp"}, {"line", 2}, {"column", 4}}); }
    catch (const std::invalid_argument&) { unsupported_point = true; }
    assert(unsupported_point);
    auto range = type_context_query(report, {{"source", "a.cpp"}, {"beginByte", 10}, {"endByte", 13}});
    assert(range.at("observations").size() == 1);
    assert(range.at("observations")[0].at("observation").at("range").at("endByte") == 13);
    assert(type_context_query(report, {{"source", "a.cpp"}, {"beginByte", 11}, {"endByte", 13}})
        .at("observations").empty());
    for(auto offset:{10,11,12}){
        auto hit=type_context_query(report,{{"source","a.cpp"},{"byteOffset",offset}});
        assert(hit.at("observations")==range.at("observations"));
    }
    for(auto offset:{9,13,14})assert(type_context_query(report,{{"source","a.cpp"},{"byteOffset",offset}}).at("observations").empty());
    assert(type_context_query(report,{{"source","b.cpp"},{"byteOffset",11}}).at("observations").empty());
    assert(type_context_query(report,{{"source","a.cpp"},{"byteOffset",11},{"typeId",3}}).at("observations")==range.at("observations"));
    assert(type_context_query(report,{{"source","a.cpp"},{"byteOffset",11},{"typeId",99}}).at("observations").empty());
    for(const auto& invalid:{Json{{"byteOffset",11}},Json{{"source","a.cpp"},{"byteOffset",-1}},
            Json{{"source","a.cpp"},{"byteOffset",1.5}},Json{{"source","a.cpp"},{"byteOffset",true}},
            Json{{"source","a.cpp"},{"byteOffset",11},{"line",2},{"column",4}},
            Json{{"source","a.cpp"},{"byteOffset",11},{"beginByte",10},{"endByte",13}}}){
        bool rejected=false;try{(void)type_context_query(report,invalid);}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
    }
    auto malformed=report;
    malformed["observations"][1]["range"]["endByte"]=10;
    assert(type_context_query(malformed,{{"source","a.cpp"},{"byteOffset",10}}).at("observations").empty());
    malformed["observations"][1]["range"]={{"source","a.cpp"},{"beginByte",10},{"endByte",13}};
    assert(type_context_query(malformed,{{"source","a.cpp"},{"byteOffset",11}}).at("observations").empty());
    malformed["observations"][1]["range"]={{"file","a.cpp"},{"beginByte",10.0},{"endByte",13}};
    assert(type_context_query(malformed,{{"source","a.cpp"},{"byteOffset",11}}).at("observations").empty());
    const Json exact = {{"source","a.cpp"},{"beginByte",10},{"endByte",13}};
    assert(type_context_query(malformed,exact).at("observations").empty()); // float offset
    malformed["observations"][1]["range"]={{"source","a.cpp"},{"beginByte",10},{"endByte",13}};
    assert(type_context_query(malformed,exact).at("observations").empty());
    malformed["observations"][1]["range"]["file"]="actual.cpp";
    assert(type_context_query(malformed,exact).at("observations").empty());
    assert(type_context_query(malformed,{{"source","actual.cpp"},{"beginByte",10},{"endByte",13}}).at("observations").size()==1);
    bool unsupported_offset=false;try{(void)type_context_query(unsupported,{{"source","a.cpp"},{"byteOffset",11}});}catch(const std::invalid_argument&){unsupported_offset=true;}assert(unsupported_offset);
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

    // Context graph traverses report-local member owners and explicit references,
    // preserving parameter index and unknown references instead of inferring types.
    const Json member_report{
        {"format", "cxc.editor-facts.v1"}, {"columnUnit", "byte"},
        {"types", Json::array({
            {{"id", 1}, {"kind", "builtin"}},
            {{"id", 2}, {"kind", "record"}},
            {{"id", 3}, {"kind", "function"}, {"element", {{"typeId", 1}}},
                {"parameters", Json::array({{{"type", 1}}, {{"typeId", 77}}})}},
            {{"id", 4}, {"kind", "member-pointer"}, {"element", 3}, {"owner", {{"typeId", 2}}}},
            {{"id", 5}, {"kind", "record"}, {"aliasOf", 4}}
        })},
        {"observations", Json::array({{{"file", "member.cpp"}, {"line", 1}, {"column", 1}, {"computed", 5}}})}
    };
    const auto member = type_context_query(member_report, {{"source", "member.cpp"}, {"line", 1}, {"column", 1}});
    assert(member.at("nodes").size() == 5);
    auto edge_status = [&](int id, const char* field, int target, const char* status, int position=-1) {
        for (const auto& node : member.at("nodes")) if (node.at("id") == id)
            for (const auto& edge : node.at("edges"))
                if (edge.at("field") == field && edge.at("target") == target && edge.at("status") == status &&
                    (position < 0 || edge.at("position") == position)) return true;
        return false;
    };
    assert(edge_status(5, "aliasOf", 4, "resolved"));
    assert(edge_status(4, "owner", 2, "resolved"));
    assert(edge_status(3, "element", 1, "resolved"));
    assert(edge_status(3, "parameters", 1, "resolved", 0));
    assert(edge_status(3, "parameters", 77, "unknown", 1));
    const auto limited_member = type_context_query(member_report, {{"typeId", 5}}, 2);
    assert(limited_member.at("truncated") == true);

    // Optional real compiler report acceptance: compare exact returned
    // record to the original report, not a guessed type spelling.
    if (argc == 2) {
        std::ifstream file(argv[1]);
        Json actual; file >> actual;
        bool resolved = false;
        for (const auto& obs : actual["observations"]) {
            if (!obs.contains("computed") || obs["computed"].is_null() ||
                !obs.contains("file") || !obs.contains("line") || !obs.contains("column") ||
                obs["line"] == 0 || obs["column"] == 0 ||
                obs.value("extent", std::string{}) == "byte-range") continue;
            auto selected = type_context_query(actual, {{"source", obs["file"]},
                {"line", obs["line"]}, {"column", obs["column"]}, {"typeId", obs["computed"]}});
            for (const auto& match : selected["observations"]) {
                if (match["observation"] != obs) continue;
                for (const auto& type : match["types"]) {
                    if (type["role"] != "computed" || type["status"] != "resolved") continue;
                    for (const auto& row : actual["types"])
                        if (row["id"] == obs["computed"] && row == type["record"]) resolved = true;
                }
            }
            if (resolved) break;
        }
        assert(resolved);
    }
}
