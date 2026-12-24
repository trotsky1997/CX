// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_native_type_uses.hpp"
#include <cassert>

using namespace cx;
using namespace cx::editor;

static Session uses_fixture() {
    Session session;
    session.snapshot = 17;
    const string uri = "file:///main.cpp";
    session.documents[uri] = {{"uri", uri}, {"version", 4}, {"text", "int value;\n"}};
    Json report = {
        {"format", "cxc.editor-facts.v1"}, {"unit", "unit-a"},
        {"types", Json::array({
            {{"id", 1}, {"kind", "integer"}},
            {{"id", 2}, {"kind", "pointer"}, {"element", 1}},
            {{"id", 3}, {"kind", "function"}, {"owner", 1},
             {"parameters", Json::array({1, Json{{"type", 1}}, Json{{"typeId", 1}}, "1"})}}
        })},
        {"entities", Json::array({
            {{"id", 10}, {"type", 1}, {"file", "main.cpp"}, {"line", 1},
             {"callContext", {{"returnType", 1}, {"parameters", Json::array({
                 {{"type", 2}}, {{"type", 1}}
             })}}}}
        })},
        {"occurrences", Json::array({
            {{"entity", 10}, {"computed", 1}, {"declared", 1}, {"expected", 1},
             {"file", "main.cpp"}, {"line", 2}}
        })},
        {"observations", Json::array({
            {{"entity", 10}, {"expected", 1}, {"file", "other.cpp"}, {"line", 8}},
            {{"text", "1"}, {"type", "1"}}
        })}
    };
    session.analyzer_materials.push_back({{"snapshot", session.snapshot},
        {"documents", session.documents}, {"report", report}});
    return session;
}

static void expect_fault(const Session& session, const Json& params, int code) {
    bool caught = false;
    try { (void)native_type_uses(session, params); }
    catch (const RpcFault& fault) { caught = fault.code == code; }
    assert(caught);
}

int main() {
    auto session = uses_fixture();
    auto uses = native_type_uses(session, {{"typeId", 1}, {"snapshot", 17}});
    assert(uses.at("compilerMaterial") == 0);
    assert(uses.at("snapshot") == 17);
    assert(uses.at("total") == 12);
    assert(uses.at("matches").size() == 12);
    assert(uses.at("truncated") == false);
    const auto& matches = uses.at("matches");
    assert(matches.at(0).at("field") == "element");
    assert(matches.at(1).at("field") == "owner");
    assert(matches.at(2).at("field") == "parameters");
    assert(matches.at(2).at("index") == 0);
    assert(matches.at(4).at("index") == 2);
    assert(matches.at(7).at("field") == "callContext.parameters.type");
    assert(matches.at(7).at("index") == 1);
    assert(matches.at(8).at("record").at("line") == 2);
    assert(matches.at(11).at("table") == "observations");
    assert(matches.at(11).at("record").at("file") == "other.cpp");
    assert(matches.at(11).at("record").at("line") == 8);

    auto limited = native_type_uses(session, {{"typeId", 1}, {"maxResults", 3}});
    assert(limited.at("total") == 12);
    assert(limited.at("matches").size() == 3);
    assert(limited.at("truncated") == true);
    auto count = native_type_uses(session, {{"typeId", 1}, {"maxResults", 0}});
    assert(count.at("matches").empty());
    assert(count.at("total") == 12 && count.at("truncated") == true);
    expect_fault(session, {{"typeId", 1}, {"maxResults", -1}}, -32602);
    expect_fault(session, {{"typeId", 1}, {"maxResults", 1.5}}, -32602);
    expect_fault(session, {{"typeId", 1}, {"maxResults", 1001}}, -32602);

    auto second = session.analyzer_materials.at(0);
    second["report"]["unit"] = "unit-b";
    second["report"]["types"] = Json::array({{{"id", 1}}});
    second["report"]["entities"] = Json::array({{{"id", 77}, {"type", 1}, {"file", "b.cpp"}, {"line", 9}}});
    second["report"]["occurrences"] = Json::array();
    second["report"]["observations"] = Json::array();
    session.analyzer_materials.push_back(second);
    expect_fault(session, {{"typeId", 1}}, -32602);
    auto other = native_type_uses(session, {{"typeId", 1}, {"compilerMaterial", 1}});
    assert(other.at("total") == 1);
    assert(other.at("matches").at(0).at("record").at("file") == "b.cpp");
    assert(other.at("matches").at(0).at("record").at("id") == 77);
    auto first = native_type_uses(session, {{"typeId", 1}, {"compilerMaterial", 0}});
    assert(first.at("total") == 12);

    expect_fault(session, {{"typeId", 99}, {"compilerMaterial", 0}}, -32602);
    expect_fault(session, {{"typeId", 1}, {"compilerMaterial", 0}, {"snapshot", 16}}, -32802);
    session.documents.begin().value()["text"] = "int changed;\n";
    expect_fault(session, {{"typeId", 1}, {"compilerMaterial", 0}}, -32802);
    session = uses_fixture();
    session.analyzer_materials.at(0)["report"]["types"].push_back({{"id", 1}});
    expect_fault(session, {{"typeId", 1}}, -32602);
    session = uses_fixture();
    session.analyzer_materials = Json::array();
    expect_fault(session, {{"typeId", 1}}, -32602);
    // Returned records remain owned after the source material is released.
    assert(uses.at("matches").at(11).at("record").at("line") == 8);

    session = uses_fixture();
    auto& report = session.analyzer_materials.at(0)["report"];
    report["types"] = Json::array({
        {{"id", 0}}, {{"id", 1}}, {{"id", "1"}},
        {{"id", 4}, {"alias", 1}, {"aliasOf", {{"typeId", 1}}},
         {"underlying", {{"type", 1}}}, {"underlyingType", 1},
         {"pointee", {{"typeId", 1}, {"type", "1"}}},
         {"qualified", "1"}, {"unqualified", 1}},
        {{"id", 5}, {"alias", {{"name", "1"}}}, {"pointee", 0},
         {"qualified", nullptr}, {"unqualified", false}}
    });
    report["entities"] = Json::array();
    report["occurrences"] = Json::array();
    report["observations"] = Json::array();
    auto numeric = native_type_uses(session, {{"typeId", 1}});
    assert(numeric.at("total") == 6);
    const char* fields[] = {"alias", "aliasOf", "underlying", "underlyingType", "pointee", "unqualified"};
    for (std::size_t i = 0; i < 6; ++i) {
        const auto& match = numeric.at("matches").at(i);
        assert(match.at("table") == "types");
        assert(match.at("rowIndex") == 3);
        assert(match.at("field") == fields[i]);
        assert(match.at("typeId") == 1);
    }
    auto text = native_type_uses(session, {{"typeId", "1"}});
    assert(text.at("total") == 1);
    assert(text.at("matches").at(0).at("field") == "qualified");
    auto zero = native_type_uses(session, {{"typeId", 0}});
    assert(zero.at("total") == 0);
    auto prefix = native_type_uses(session, {{"typeId", 1}, {"maxResults", 2}});
    assert(prefix.at("total") == 6 && prefix.at("truncated") == true);
    assert(prefix.at("matches").at(1).at("field") == "aliasOf");
    session.documents.begin().value()["version"] = 5;
    expect_fault(session, {{"typeId", 1}}, -32802);
    session = uses_fixture();
    session.analyzer_materials.at(0)["snapshot"] = 16;
    expect_fault(session, {{"typeId", 1}}, -32802);
}
