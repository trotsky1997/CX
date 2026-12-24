// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_native_type_graph.hpp"
#include <cassert>
using namespace cx;
using namespace cx::editor;

static Session graph_fixture() {
    Session session;
    session.snapshot = 17;
    const string uri = "file:///main.cpp";
    session.documents[uri] = {{"uri", uri}, {"version", 4}, {"text", "int value;\n"}};
    Json report = {{"format", "cxc.editor-facts.v1"}, {"unit", "unit-a"},
        {"types", Json::array({
            {{"id", 1}, {"kind", "function"}, {"spelling", "int(int*)"}, {"element", 2}, {"parameters", Json::array({3})}},
            {{"id", 2}, {"kind", "integer"}, {"spelling", "int"}},
            {{"id", 3}, {"kind", "pointer"}, {"element", 1}}
        })}};
    report["typeShapeQueries"] = {{"requested", "cpu"}, {"device", "cpu"}, {"status", "computed"}, {"rows", Json::array({
        {{"sourceTypeId", 2}, {"targetTypeId", 2}, {"shapeEquality", "equal"}, {"file", "main.cpp"}, {"line", 1}, {"column", 1}}})}};
    session.analyzer_materials.push_back({{"snapshot", session.snapshot},
        {"documents", session.documents}, {"report", report}});
    return session;
}

static void expect_fault(const Session& session, const Json& params, int code) {
    bool caught = false;
    try { (void)native_type_graph(session, params); }
    catch (const RpcFault& fault) { caught = fault.code == code; }
    assert(caught);
}

int main() {
    auto session = graph_fixture();
    auto graph = native_type_graph(session, {{"typeId", 1}, {"snapshot", 17}});
    assert(graph.at("nodes").size() == 3);
    assert(graph.at("typeShapeQueries").at("rows").at(0).at("shapeEquality") == "equal");
    assert(graph.at("typeShapeQueries").at("compatibilityInferred") == false);
    assert(graph.at("edges").size() == 3);
    assert(graph.at("truncated") == false);
    assert(graph.at("edges").at(1).at("field") == "parameters");
    assert(graph.at("edges").at(2).at("to") == 1);
    session.analyzer_materials.at(0)["report"]["types"].at(2)["element"] = 99;
    auto missing = native_type_graph(session, {{"typeId", 3}});
    assert(missing.at("unresolved").at(0) == 99);
    assert(missing.at("edges").at(0).at("status") == "unresolved");
    session.analyzer_materials = Json::array();
    assert(graph.at("nodes").at(0).at("spelling") == "int(int*)");
    expect_fault(session, {{"typeId", 1}}, -32602);

    session = graph_fixture();
    expect_fault(session, {{"typeId", 88}}, -32602);
    expect_fault(session, {{"typeId", 1}, {"snapshot", 16}}, -32802);
    expect_fault(session, {{"typeId", 1}, {"compilerMaterial", -1}}, -32602);
    session.documents.begin().value()["text"] = "int changed;\n";
    expect_fault(session, {{"typeId", 1}, {"compilerMaterial", 0}}, -32802);
    expect_fault(session, {{"typeId", 1}}, -32802);

    session = graph_fixture();
    session.analyzer_materials.push_back(session.analyzer_materials.at(0));
    expect_fault(session, {{"typeId", 1}}, -32602);
    assert(native_type_graph(session, {{"typeId", 1}, {"compilerMaterial", 1}}).at("compilerMaterial") == 1);

    session = graph_fixture();
    auto& native_types = session.analyzer_materials.at(0)["report"]["types"];
    native_types = Json::array({
        {{"id",1},{"kind",0},{"element",0}},
        {{"id",2},{"kind",1},{"element",0}},
        {{"id",3},{"kind",8},{"element",1},{"owner",2}},
        {{"id",4},{"kind",12},{"element",0},{"parameters",Json::array({3,1,3})}}
    });
    auto pack = native_type_graph(session, {{"typeId",4},{"compilerMaterial",0},{"snapshot",17}});
    assert(pack.at("nodes").size()==4);
    assert(pack.at("unresolved").empty());
    assert(pack.at("edges").size()==5);
    assert(pack.at("edges").at(0).at("index")==0);
    assert(pack.at("edges").at(2).at("index")==2);
    assert(pack.at("edges").at(4).at("field")=="owner");
    assert(pack.at("edges").at(4).at("to")==2);

    session = graph_fixture();
    auto& aliases = session.analyzer_materials.at(0)["report"]["types"];
    aliases = Json::array({
        {{"id", 1}, {"alias", "1"}, {"aliasOf", 2}, {"underlying", 0}, {"underlyingType", 99}},
        {{"id", "1"}, {"qualified", {{"typeId", 3}}}},
        {{"id", 2}, {"unqualified", 3}},
        {{"id", 3}, {"pointee", 1}}
    });
    auto alias_graph = native_type_graph(session, {{"typeId", 1}});
    assert(alias_graph.at("nodes").size() == 4);
    assert(alias_graph.at("edges").size() == 6);
    assert(alias_graph.at("edges").at(0).at("field") == "alias");
    assert(alias_graph.at("edges").at(0).at("to") == "1");
    assert(alias_graph.at("unresolved") == Json::array({99}));
    assert(alias_graph.at("edges").back().at("field") == "pointee");
    assert(alias_graph.at("edges").back().at("to") == 1);
    assert(alias_graph.at("edges").back().at("status") == "available");
    assert(!alias_graph.at("truncated").get<bool>());
    aliases.push_back({{"id", 0}});
    auto zero_graph = native_type_graph(session, {{"typeId", 1}});
    assert(zero_graph.at("edges").at(2).at("field") == "underlying");
    assert(zero_graph.at("edges").at(2).at("to") == 0);
    assert(zero_graph.at("nodes").size() == 5);

    session = graph_fixture();
    auto& types = session.analyzer_materials.at(0)["report"]["types"];
    types = Json::array();
    for (int i = 0; i < 100; ++i) types.push_back({{"id", i}, {"element", i + 1}});
    auto limited = native_type_graph(session, {{"typeId", 0}});
    assert(limited.at("truncated") == true);
    assert(limited.at("nodes").size() == 33);
    assert(limited.at("edges").back().at("status") == "limited");
}
