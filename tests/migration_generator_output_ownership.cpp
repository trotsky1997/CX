// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    auto make_action=[](const char* id,int line) {
        GeneratorAction a; a.id=id; a.program="fixture-tool";
        a.origin={"CMakeLists.txt",line,3}; return a;
    };
    auto before=make_action("prepare",11);
    before.outputs={"gen/one.hpp","gen/stamp"};
    auto after=make_action("consumer",22);
    after.inputs={"gen/one.hpp","ordinary.txt"};
    after.order_only={"gen/stamp","ordinary-dir"};
    after.outputs={"gen/result.hpp"};
    auto unused=make_action("unused",33);
    unused.outputs={"other/result.hpp"};
    Graph graph; graph.generators={before,after,unused};
    Target t; t.kind="app"; t.name="viewer"; t.output="viewer";
    t.origin={"CMakeLists.txt",5,3}; t.units={{"viewer.cpp",t.origin,{},false}};
    t.generators={after,before}; // Native planner infers edges from paths.
    graph.targets.emplace("viewer",t); graph.roots={"viewer"};
    auto result=graph.data();
    assert(result.at("targets")[0].at("config").at("native").at("generators").at("actions")[0].at("dependsOn").empty());
    assert(result.at("generators").at("actions")[0].at("outputs")==Json(before.outputs));
    auto shared=graph;
    auto second=t; second.name="other"; second.output="other";
    shared.targets.emplace("other",second);
    assert(shared.data().at("targets").size()==2);
    auto rejects=[&](const Graph& specimen,int line,const char* msg) {
        bool rejected=false;
        try { (void)specimen.data(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==line &&
                   d.at("column")==3 && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected);
    };
    auto bad=graph;
    bad.generators[2].outputs={"gen/one.hpp"};
    rejects(bad,33,"multiple declarations of generated output gen/one.hpp");
    bad=graph;
    bad.generators[0].outputs.push_back("gen/stamp");
    rejects(bad,11,"multiple declarations of generated output gen/stamp");
    bad=graph;
    bad.targets.at("viewer").generators={after};
    rejects(bad,22,"target generated action needs its graph output producer: prepare");
    bad.generators[1].inputs={"ordinary.txt"};
    bad.targets.at("viewer").generators={bad.generators[1]};
    rejects(bad,22,"target generated action needs its graph output producer: prepare");
    assert(graph.data()==result);
}
