// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt",19,3};
    auto make=[&](const char* name,const char* kind) {
        Target t; t.name=name; t.kind=kind; t.output=name; t.origin=origin;
        t.units={{string(name)+".cpp",origin,{},false}}; return t;
    };
    Graph graph;
    graph.targets.emplace("lib",make("lib","static"));
    graph.targets.emplace("tool",make("tool","app"));
    auto app=make("viewer","app"); app.dependencies={"lib"};
    app.build_only={"tool"}; app.order={"lib"};
    graph.targets.emplace("viewer",app); graph.roots={"viewer"};
    auto row=[](const Graph& g) { return g.data().at("targets").back(); };
    assert(row(graph).at("imports")==Json::object());
    const Json descriptor={{"dependency","fixture-registry:fixture@1.0.0"}};
    graph.targets.at("viewer").imports["external"]=descriptor;
    graph.targets.at("viewer").order={"lib","external","lib","external"};
    auto result=row(graph);
    assert(result.at("imports").at("external")==descriptor);
    assert(result.at("linkOrder")==Json::array({"lib","external","lib","external"}));
    assert(result.at("orderOnly")==Json::array({"tool"}));

    auto rejects=[&](const Graph& specimen,const char* msg) {
        bool rejected=false;
        try { (void)specimen.data(); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-dependency");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==19 &&
                   d.at("column")==3 && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected);
    };
    auto bad=graph;
    bad.targets.at("viewer").imports=Json::array({descriptor});
    rejects(bad,"target imports must be a keyed object");
    bad=graph; bad.targets.at("viewer").imports=nullptr;
    rejects(bad,"target imports must be a keyed object");
    bad=graph; bad.targets.at("viewer").imports["external"]="fixture";
    rejects(bad,"target import requires a nonempty alias and object descriptor");
    bad=graph; bad.targets.at("viewer").imports[""]=descriptor;
    rejects(bad,"target import requires a nonempty alias and object descriptor");
    bad=graph; bad.targets.at("viewer").imports["lib"]=descriptor;
    rejects(bad,"import name collides with workspace dependency");
    bad=graph; bad.targets.at("viewer").imports["tool"]=descriptor;
    rejects(bad,"import name collides with order-only workspace dependency");
    assert(row(graph)==result);
}
