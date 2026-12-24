// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/context.hpp>
#include <cassert>

using namespace cx::analyzer;

int main() {
    const Json report{
        {"format", "cxc.editor-facts.v1"},
        {"unit", "callable-unit"},
        {"columnUnit", "byte"}, {"observations", Json::array()},
        {"types", Json::array({
            {{"id", 1}, {"kind", 1}, {"cppSpelling", "int"}},
            {{"id", 2}, {"kind", 10}, {"cppSpelling", "int(int, ...) const &"},
             {"element", 1}, {"parameters", Json::array({1})},
             {"variadic", true}, {"cv", "const"}, {"refQualifier", "lvalue"}},
            {{"id", 3}, {"kind", 11}, {"cppSpelling", "Owner"}},
            {{"id", 4}, {"kind", 8}, {"cppSpelling", "member function pointer"},
             {"element", 2}, {"owner", 3}},
            {{"id", 5}, {"kind", 5}, {"cppSpelling", "function pointer"}, {"element", 2}},
            {{"id", 6}, {"kind", 5}, {"element", 7}},
            {{"id", 7}, {"kind", 6}, {"element", 6}},
            {{"id", 8}, {"kind", 10}, {"element", 99},
             {"parameters", Json::array({1})}},
            {{"id", 9}, {"kind", 10}, {"parameters", Json::array()}},
            {{"id", 10}, {"kind", 7}, {"element", 5}}
        })}
    };

    Snapshot snapshot;
    snapshot.id = 42;
    Context context(snapshot);
    context.import_report(report, "callable-material");
    const auto materials = context.analyze().at("materials");
    assert(materials.is_array() && materials.size() == 1);
    const Json material_id = materials.at(0).at("id");
    const auto signature = [&](int type_id) {
        return context.query(Json{{"kind", "callableSignature"}, {"typeId", type_id},
                                  {"snapshot", snapshot.id}, {"materialId", material_id}});
    };

    const auto direct = signature(2);
    assert(direct.at("snapshot") == snapshot.id);
    assert(direct.at("materialId") == material_id);
    assert(direct.at("typeId") == 2);
    assert(direct.at("status") == "available");
    assert(direct.at("form") == "direct");
    assert(direct.at("graphTruncated") == false);
    assert(direct.at("parametersTruncated") == false);
    assert(direct.at("wrappers").empty());
    assert(direct.at("function").at("id") == 2);
    assert(direct.at("function").at("variadic") == true);
    assert(direct.at("function").at("cv") == "const");
    assert(direct.at("function").at("refQualifier") == "lvalue");
    assert(direct.at("returnType").at("status") == "resolved");
    assert(direct.at("returnType").at("typeId") == 1);
    assert(direct.at("returnType").at("record").at("cppSpelling") == "int");
    assert(direct.at("parameters").size() == 1);
    const auto& parameter = direct.at("parameters").at(0);
    assert(parameter.at("index") == 0 && parameter.at("reference") == 1);
    assert(parameter.at("status") == "resolved" && parameter.at("typeId") == 1);

    const auto pointer = signature(5);
    assert(pointer.at("status") == "available" && pointer.at("form") == "wrapped");
    assert(pointer.at("wrappers").size() == 1);
    assert(pointer.at("wrappers").at(0).at("id") == 5);
    assert(pointer.at("function") == direct.at("function"));
    assert(pointer.at("returnType") == direct.at("returnType"));
    assert(pointer.at("parameters") == direct.at("parameters"));

    const auto member = signature(4);
    assert(member.at("status") == "available" && member.at("form") == "wrapped");
    assert(member.at("wrappers").size() == 1);
    assert(member.at("wrappers").at(0).at("id") == 4);
    assert(member.at("wrappers").at(0).at("owner") == 3);
    assert(member.at("function") == direct.at("function"));

    const auto nested = signature(10);
    assert(nested.at("status") == "available");
    assert(nested.at("wrappers").size() == 2);
    assert(nested.at("wrappers").at(0).at("id") == 10);
    assert(nested.at("wrappers").at(1).at("id") == 5);
    assert(nested.at("function") == direct.at("function"));

    const auto cycle = signature(6);
    assert(cycle.at("status") == "cycle" && cycle.at("reason") == "wrapper-cycle");
    assert(cycle.at("stoppedAt") == 6);
    assert(cycle.at("wrappers").size() == 2);
    assert(cycle.at("function").is_null());
    assert(cycle.at("form") == "undetermined");

    const auto missing = signature(8);
    assert(missing.at("status") == "unresolved");
    assert(missing.at("reason") == "incomplete-function-types");
    assert(missing.at("returnType").at("status") == "unresolved");
    assert(missing.at("returnType").at("reason") == "type-record-unavailable");
    assert(missing.at("returnType").at("typeId") == 99);
    assert(missing.at("parameters").at(0).at("status") == "resolved");

    const auto no_result = signature(9);
    assert(no_result.at("status") == "unresolved");
    assert(no_result.at("returnType").at("reason") == "missing-type-reference");
    assert(no_result.at("parameters").empty());

    const auto non_function = signature(1);
    assert(non_function.at("status") == "unsupported");
    assert(non_function.at("reason") == "non-function-type");
    assert(non_function.at("terminalRecord").at("id") == 1);
    assert(non_function.at("stoppedAt") == 1);

    const auto stale = context.query(Json{{"kind", "callableSignature"}, {"typeId", 2},
        {"snapshot", snapshot.id + 1}, {"materialId", material_id}});
    assert(stale.at("status") == "stale" && stale.at("snapshot") == snapshot.id);
}
