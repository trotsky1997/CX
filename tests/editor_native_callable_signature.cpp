// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_native_callable_signature.hpp"
#include <cassert>

using namespace cx;
using namespace cx::editor;

static Session signature_fixture() {
    Session session;
    session.snapshot = 17;
    const string uri = "file:///main.cpp";
    session.documents[uri] = {{"uri", uri}, {"version", 4}, {"text", "int value;\n"}};
    Json report = {{"format", "cxc.editor-facts.v1"}, {"unit", "unit-a"},
        {"types", Json::array({
            {{"id", 1}, {"kind", 10}, {"typeKindName", "function"},
             {"element", 2}, {"parameters", Json::array({3, 2})},
             {"variadic", true}, {"cv", "const"}, {"refQualifier", "&"},
             {"cppSpelling", "int(double, ...) const &"}},
            {{"id", 2}, {"kind", 1}, {"cppSpelling", "int"}},
            {{"id", 3}, {"kind", 2}, {"cppSpelling", "double"}},
            {{"id", 4}, {"kind", 5}, {"element", 1}},
            {{"id", 5}, {"kind", 6}, {"element", 4}},
            {{"id", 6}, {"kind", 7}, {"element", 5}},
            {{"id", 7}, {"kind", 8}, {"element", 1}, {"owner", 8},
             {"cppSpelling", "int (C::*)(double, ...) const &"}},
            {{"id", 8}, {"kind", 3}, {"cppSpelling", "C"}},
            {{"id", 9}, {"kind", 18}, {"element", 1}},
            {{"id", 10}, {"kind", "pointer"}, {"element", 11}},
            {{"id", 11}, {"kind", "lvalue-reference"}, {"element", 10}},
            {{"id", 12}, {"kind", 5}, {"element", 99}},
            {{"id", 13}, {"kind", 5}, {"cppSpelling", "int (*)()"}},
            {{"id", 14}, {"kind", 1}, {"cppSpelling", "int()"}},
            {{"id", 15}, {"kind", "unknown"}, {"typeKindName", "function"},
             {"element", 99}, {"parameters", Json::array({3, 98})}},
            {{"id", 16}, {"kind", 10}, {"element", 2}},
            {{"id", "legacy"}, {"kind", "function"}, {"element", 2},
             {"parameters", Json::array({Json{{"typeId", 3}}})}}
        })}};
    session.analyzer_materials.push_back({{"snapshot", session.snapshot},
        {"documents", session.documents}, {"report", report}});
    return session;
}

static void expect_fault(const Session& session, const Json& params, int code) {
    bool caught = false;
    try { (void)native_callable_signature(session, params); }
    catch (const RpcFault& fault) { caught = fault.code == code; }
    assert(caught);
}

int main() {
    auto session = signature_fixture();
    auto direct = native_callable_signature(session, {{"typeId", 1}, {"snapshot", 17}});
    assert(direct.at("kind") == "cx.native-callable-signature/1");
    assert(direct.at("status") == "available");
    assert(direct.at("form") == "direct");
    assert(direct.at("compilerMaterial") == 0);
    assert(direct.at("snapshot") == 17);
    assert(direct.at("wrappers").empty());
    assert(direct.at("function").at("variadic") == true);
    assert(direct.at("function").at("refQualifier") == "&");
    assert(direct.at("returnType").at("record").at("id") == 2);
    assert(direct.at("parameters").size() == 2);
    assert(direct.at("parameters").at(0).at("record").at("id") == 3);
    assert(direct.at("parameters").at(1).at("index") == 1);

    auto wrapped = native_callable_signature(session, {{"typeId", 6}});
    assert(wrapped.at("status") == "available");
    assert(wrapped.at("form") == "wrapped");
    assert(wrapped.at("wrappers").size() == 3);
    assert(wrapped.at("wrappers").at(0).at("id") == 6);
    assert(wrapped.at("wrappers").at(1).at("id") == 5);
    assert(wrapped.at("wrappers").at(2).at("id") == 4);
    assert(wrapped.at("function").at("id") == 1);
    auto member = native_callable_signature(session, {{"typeId", 7}});
    assert(member.at("wrappers").at(0).at("id") == 7);
    assert(member.at("wrappers").at(0).at("owner") == 8);
    assert(member.at("function").at("id") == 1);
    auto block = native_callable_signature(session, {{"typeId", 9}});
    assert(block.at("status") == "available");
    assert(block.at("wrappers").at(0).at("kind") == 18);

    auto cycle = native_callable_signature(session, {{"typeId", 10}});
    assert(cycle.at("status") == "cycle");
    assert(cycle.at("stoppedAt") == 10);
    assert(cycle.at("wrappers").size() == 2);
    auto missing = native_callable_signature(session, {{"typeId", 12}});
    assert(missing.at("status") == "unresolved");
    assert(missing.at("stoppedAt") == 99);
    auto no_element = native_callable_signature(session, {{"typeId", 13}});
    assert(no_element.at("reason") == "missing-wrapper-element");
    auto nonfunction = native_callable_signature(session, {{"typeId", 14}});
    assert(nonfunction.at("status") == "unsupported");
    assert(nonfunction.at("function").is_null());
    auto incomplete = native_callable_signature(session, {{"typeId", 15}});
    assert(incomplete.at("status") == "unresolved");
    assert(incomplete.at("returnType").at("typeId") == 99);
    assert(incomplete.at("parameters").at(1).at("status") == "unresolved");
    auto no_parameters = native_callable_signature(session, {{"typeId", 16}});
    assert(no_parameters.at("status") == "unresolved");
    auto legacy = native_callable_signature(session, {{"typeId", "legacy"}});
    assert(legacy.at("status") == "available");
    assert(legacy.at("parameters").at(0).at("typeId") == 3);

    expect_fault(session, {{"typeId", 999}}, -32602);
    expect_fault(session, {{"typeId", 1}, {"snapshot", 16}}, -32802);
    expect_fault(session, {{"typeId", 1}, {"compilerMaterial", -1}}, -32602);
    auto second = session.analyzer_materials.at(0);
    second["report"]["types"].at(0)["cppSpelling"] = "other unit";
    session.analyzer_materials.push_back(second);
    expect_fault(session, {{"typeId", 1}}, -32602);
    auto selected = native_callable_signature(session, {{"typeId", 1}, {"compilerMaterial", 1}});
    assert(selected.at("compilerMaterial") == 1);
    assert(selected.at("function").at("cppSpelling") == "other unit");
    auto first = native_callable_signature(session, {{"typeId", 1}, {"compilerMaterial", 0}});
    assert(first.at("function").at("cppSpelling") == "int(double, ...) const &");
    session.documents.begin().value()["text"] = "int changed;\n";
    expect_fault(session, {{"typeId", 1}, {"compilerMaterial", 0}}, -32802);
    expect_fault(session, {{"typeId", 1}}, -32802);
    session.analyzer_materials = Json::array();
    assert(direct.at("function").at("id") == 1);
    assert(selected.at("function").at("cppSpelling") == "other unit");

    session = signature_fixture();
    auto& types = session.analyzer_materials.at(0)["report"]["types"];
    types = Json::array();
    for (int i = 1; i <= 40; ++i)
        types.push_back({{"id", i}, {"kind", 5}, {"element", i + 1}});
    types.push_back({{"id", 41}, {"kind", 10}, {"element", 42}, {"parameters", Json::array()}});
    types.push_back({{"id", 42}, {"kind", 1}});
    auto limited = native_callable_signature(session, {{"typeId", 1}});
    assert(limited.at("status") == "limited");
    assert(limited.at("graphTruncated") == true);
    assert(limited.at("wrappers").size() <= 32);

    session = signature_fixture();
    auto& function = session.analyzer_materials.at(0)["report"]["types"].at(0);
    function["parameters"] = Json::array();
    for (int i = 0; i < 300; ++i) function["parameters"].push_back(2);
    auto bounded = native_callable_signature(session, {{"typeId", 1}});
    assert(bounded.at("status") == "limited");
    assert(bounded.at("parametersTruncated") == true);
    assert(bounded.at("parameters").size() == 256);
}
