// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_alias_chain.hpp"
#include <cassert>
using namespace cx;

namespace {
using namespace cx::editor;

Json material(Json types) {
    return Json{{"snapshot", 7}, {"documents", Json::object()},
                {"report", {{"format", "cxc.editor-facts.v1"}, {"types", std::move(types)}}}};
}

void expect_fault(const Session& session, const Json& params, int code) {
    bool caught = false;
    try { (void)native_type_alias_chain(session, params); }
    catch (const RpcFault& fault) { caught = true; assert(fault.code == code); }
    assert(caught);
}
}

// Source-only test entry point for the project's test runner.
void test_editor_native_type_alias_chain() {
    using namespace cx::editor;
    Session session;
    session.snapshot = 7;
    session.analyzer_materials.push_back(material(Json::array({
        Json{{"id", "A"}, {"kind", "alias"}, {"spelling", "A"}, {"aliasOf", "P"}, {"provenance", "cpp2"}},
        Json{{"id", "P"}, {"kind", "pointer"}, {"pointee", 3}},
        Json{{"id", 3}, {"kind", "qualified"}, {"unqualified", "A"}, {"qualified", "missing"}}
    })));
    auto result = native_type_alias_chain(session, Json{{"typeId", "A"}});
    assert(result.at("nodes").size() == 3);
    assert(result.at("nodes").at(0).at("provenance") == "cpp2");
    assert(result.at("edges").size() == 4);
    assert(result.at("unresolved") == Json::array({"missing"}));
    session.analyzer_materials = Json::array();
    assert(result.at("nodes").at(0).at("spelling") == "A");

    session.analyzer_materials.push_back(material(Json::array({Json{{"id", 1}}})));
    session.analyzer_materials.push_back(material(Json::array({Json{{"id", 1}, {"spelling", "other"}}})));
    expect_fault(session, Json{{"typeId", 1}}, -32602);
    result = native_type_alias_chain(session, Json{{"typeId", 1}, {"compilerMaterial", 1}});
    assert(result.at("nodes").at(0).at("spelling") == "other");
    expect_fault(session, Json{{"typeId", "1"}, {"compilerMaterial", 1}}, -32602);
    expect_fault(session, Json{{"typeId", 1}, {"compilerMaterial", -1}}, -32602);
    expect_fault(session, Json{{"typeId", 1}, {"snapshot", 6}}, -32802);
    session.snapshot = 8;
    expect_fault(session, Json{{"typeId", 1}, {"compilerMaterial", 0}}, -32802);

    session.snapshot = 7;
    session.documents["file:///example.cpp2"] = Json{{"version", 2}, {"text", "new"}};
    session.analyzer_materials.at(0)["documents"]["file:///example.cpp2"] = Json{{"version", 2}, {"text", "old"}};
    expect_fault(session, Json{{"typeId", 1}, {"compilerMaterial", 0}}, -32802);
    session.analyzer_materials.at(0)["documents"]["file:///example.cpp2"]["text"] = "new";
    result = native_type_alias_chain(session, Json{{"typeId", 1}, {"compilerMaterial", 0},
        {"textDocument", {{"uri", "file:///example.cpp2"}, {"version", 2}}}});
    assert(result.at("nodes").size() == 1);
    expect_fault(session, Json{{"typeId", 1}, {"compilerMaterial", 0},
        {"textDocument", {{"uri", "file:///example.cpp2"}, {"version", 1}}}}, -32802);
}

int main() { test_editor_native_type_alias_chain(); }
