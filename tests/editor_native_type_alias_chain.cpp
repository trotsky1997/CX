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
    // The genuine producer's absent element sentinel must not manufacture
    // an unresolved alias. Legacy explicit record zero still owns its edge.
    session.snapshot=7;session.documents=Json::object();
    session.analyzer_materials=Json::array({material(Json::array({{{"id",1},{"element",0}}}))});
    result=native_type_alias_chain(session,{{"typeId",1}});
    assert(result.at("edges").empty()&&result.at("unresolved").empty());
    session.analyzer_materials.at(0)["report"]["types"].push_back({{"id",0}});
    result=native_type_alias_chain(session,{{"typeId",1}});
    assert(result.at("edges").size()==1&&result.at("nodes").at(1).at("id")==0);

    const string file="/tmp/aggregate-alias/main.cpp",uri=document_file_uri(path(file)),other="file:///tmp/aggregate-alias/other.cpp",text="int item;";
    session.root="/tmp/aggregate-alias";
    session.documents={{uri,{{"version",1},{"text",text}}},{other,{{"version",1},{"text","other"}}}};
    auto report=[&](const char* spelling){return Json{{"format","cxc.editor-facts.v1"},{"unit",file},{"types",Json::array({
        {{"id",1},{"spelling",spelling},{"element",0}},{{"id",2},{"aliasOf",1}}})}};};
    auto unit=[&](const char* spelling){return Json{{"status","collected"},{"source",file},{"sourceText",text},{"report",report(spelling)}};};
    auto install=[&](const Json& a,const Json& b){session.analyzer_materials=Json::array({{{"snapshot",7},{"directory",u8(session.root)},
      {"documents",session.documents},{"report",{{"format","cx-compile-facts/1"},{"units",Json::array({a,b})}}}}});};
    const auto a=unit("int"),b=unit("double");install(a,b);
    const Json p={{"snapshot",7},{"compilerMaterial",0},{"compileUnit",0},{"typeId",2},{"textDocument",{{"uri",uri},{"version",1}}}};
    result=native_type_alias_chain(session,p);
    assert(result.at("compileUnit")==0&&result.at("reportUnit")==file&&result.at("primaryUri")==uri&&result.at("edges").size()==1&&result.at("edges").at(0).at("field")=="aliasOf");
    assert(result.at("nodes").at(1).at("spelling")=="int"&&result.at("unresolved").empty());
    auto q=p;q["compileUnit"]=1;assert(native_type_alias_chain(session,q).at("nodes").at(1).at("spelling")=="double");
    q["textDocument"]["uri"]=other;expect_fault(session,q,-32802);
    q=p;q["compileUnit"]=0.0;expect_fault(session,q,-32602);
    auto stale=a;stale["sourceText"]="stale";install(stale,b);expect_fault(session,p,-32802);

}

int main() { test_editor_native_type_alias_chain(); }
