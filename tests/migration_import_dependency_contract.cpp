// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt",19,3};
    Target t; t.name="viewer"; t.kind="app"; t.output="viewer";
    t.origin=origin; t.units={{"viewer.cpp",origin,{},false}};
    Graph graph; graph.targets.emplace("viewer",t); graph.roots={"viewer"};
    assert(graph.data().at("targets")[0].at("imports").empty());
    const Json descriptor={{"target","fixture::lib"},{"package","fixture"},
                           {"dependency","fixture:package@1.0.0"},
                           {"adapter",Json{{"mode","fixture"}}}};
    auto& app=graph.targets.at("viewer");
    app.imports["external"]=descriptor; app.order={"external","external"};
    auto result=graph.data();
    assert(result.at("targets")[0].at("imports").at("external")==descriptor);
    assert(result.at("targets")[0].at("linkOrder")==Json(app.order));
    auto rejects=[&](const Json& malformed) {
        auto bad=graph;
        bad.targets.at("viewer").imports["external"]=malformed;
        bool rejected=false;
        try { (void)bad.data(); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-dependency");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==19 &&
                   d.at("column")==3 && d.at("message")=="target import requires a nonempty dependency string");
            rejected=true;
        }
        assert(rejected);
    };
    rejects(Json::object());
    for(const auto& v : {Json(nullptr),Json(123),Json(""),Json("a\r"),Json("a\n"),Json(string("a\0b",3))})
        rejects(Json{{"dependency",v}});
    assert(graph.data()==result);
}
