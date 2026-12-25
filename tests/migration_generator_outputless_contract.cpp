// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    GeneratorAction first;
    first.id="prepare"; first.program="fixture-tool"; first.always=true;
    first.origin={"CMakeLists.txt",11,3};
    GeneratorAction final;
    final.id="generate"; final.program="fixture-tool"; final.depends_on={"prepare"};
    final.outputs={"gen/output.hpp"}; final.origin={"CMakeLists.txt",22,3};
    Graph graph; graph.generators={first,final};
    Target t; t.kind="app"; t.name="viewer"; t.output="viewer";
    t.origin={"CMakeLists.txt",5,3}; t.units={{"viewer.cpp",t.origin,{},false}};
    t.generators={first,final}; graph.targets.emplace("viewer",t);
    auto report=graph.data();
    auto actions=report.at("generators").at("actions");
    assert(actions[0].at("outputs").empty() && actions[0].at("always")==true);
    assert(actions[1].at("always")==false && actions[1].at("dependsOn")==Json::array({"prepare"}));
    assert(report.at("targets")[0].at("config").at("native").at("generators").at("actions")==actions);
    auto always_output=graph;
    always_output.generators[1].always=true;
    always_output.targets.at("viewer").generators[1].always=true;
    assert(always_output.data().at("generators").at("actions")[1].at("always")==true);
    auto outputless=graph;
    outputless.generators[1].always=true;
    outputless.generators[1].outputs.clear();
    outputless.targets.at("viewer").generators[1]=outputless.generators[1];
    assert(outputless.data().at("generators").at("actions")[1].at("outputs").empty());
    auto rejects=[&](const Graph& specimen,int line) {
        bool rejected=false;
        try { (void)specimen.data(); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==line && d.at("column")==3);
            assert(d.at("message")=="generated action requires at least one output unless always=true");
            rejected=true;
        }
        assert(rejected);
    };
    auto bad=graph;
    bad.generators[0].always=false;
    rejects(bad,11);
    bad=graph;
    bad.generators[1].outputs.clear();
    rejects(bad,22);
    bad=graph;
    bad.generators[1].outputs.clear();
    bad.generators[1].restat=true;
    rejects(bad,22);
    assert(graph.data()==report);
}
