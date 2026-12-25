// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    auto make=[](const char* name,int line,const char* alias,const char* dependency) {
        Target t; t.name=name; t.kind="app"; t.output=name;
        t.origin={"CMakeLists.txt",line,3}; t.units={{string(name)+".cpp",t.origin,{},false}};
        t.imports[alias]={{"dependency",dependency}}; t.order={alias,alias}; return t;
    };
    const char* coord="fixture:package@1.0.0";
    Graph graph;
    graph.targets={{"a",make("a",11,"external",coord)},
                   {"b",make("b",22,"external",coord)}};
    auto data=graph.data();
    auto rows=data.at("targets");
    assert(rows[0].at("imports").at("external").at("dependency")==coord);
    assert(rows[1].at("imports").at("external").at("dependency")==coord);
    assert(rows[1].at("linkOrder")==Json::array({"external","external"}));
    auto distinct=graph;
    distinct.targets.at("b")=make("b",22,"other","fixture:package@2.0.0");
    assert(distinct.data().at("targets")[1].at("imports").at("other").at("dependency")=="fixture:package@2.0.0");
    auto metadata=graph;
    metadata.targets.at("b").imports["external"]["package"]="fixture";
    assert(metadata.data().at("targets")[1].at("imports").at("external").at("package")=="fixture");
    for(const auto* changed: {"fixture:package@2.0.0","other:package@1.0.0","fixture:other@1.0.0"}) {
        auto bad=graph;
        bad.targets.at("b").imports["external"]["dependency"]=changed;
        bool rejected=false;
        try { (void)bad.data(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code=="migration-dependency");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==22 &&
                   d.at("column")==3 && d.at("message")=="target import alias has conflicting represented dependency identity: external");
            rejected=true;
        }
        assert(rejected);
    }
    assert(graph.data()==data);
}
