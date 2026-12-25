// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    auto make=[](const char* id,int line) {
        GeneratorAction a; a.id=id; a.program="fixture-tool";
        a.origin={"CMakeLists.txt",line,3}; return a;
    };
    auto a=make("prepare",11);
    a.outputs={"gen//one.hpp","gen/tmp/../stamp"};
    a.inputs={"./gen/one.hpp"}; // self alias must not infer an action self-edge.
    auto b=make("consume",22);
    b.outputs={"gen/result.hpp"};
    b.inputs={"gen/./one.hpp","ordinary.txt"};
    b.order_only={"./gen/stamp"};
    Graph graph; graph.generators={a,b};
    Target t; t.kind="app"; t.name="viewer"; t.output="viewer";
    t.origin={"CMakeLists.txt",5,3}; t.units={{"viewer.cpp",t.origin,{},false}};
    t.generators={b,a}; graph.targets.emplace("viewer",t);
    auto output=graph.data();
    assert(output.at("generators").at("actions")[0].at("outputs")==Json(a.outputs));
    assert(output.at("generators").at("actions")[1].at("inputs")==Json(b.inputs));
    assert(output.at("targets")[0].at("config").at("native").at("generators").at("actions")[0].at("orderOnly")==Json(b.order_only));

    auto rejects=[&](const Graph& specimen,int line,const char* msg) {
        bool rejected=false;
        try { (void)specimen.data(); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==line &&
                   d.at("column")==3 && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected);
    };
    auto bad=graph;
    bad.generators[1].outputs={"./gen/one.hpp"};
    rejects(bad,22,"multiple declarations of generated output gen/one.hpp");
    bad=graph;
    bad.targets.at("viewer").generators={b};
    rejects(bad,22,"target generated action needs its graph output producer: prepare");
    bad=graph;
    bad.generators[0].inputs.push_back("gen/./result.hpp");
    bad.targets.at("viewer").generators[1]=bad.generators[0];
    rejects(bad,22,"generated action dependency cycle at consume -> prepare");
    for (const auto& value : Strings{"","/absolute","../escape","gen/..","gen/a\n",string("a\0b",3)}) {
        bad=graph;
        bad.generators[0].outputs={value};
        rejects(bad,11,"generated action path must name a relative file or directory");
    }
    bad=graph;
    bad.generators[1].inputs={"../input"};
    rejects(bad,22,"generated action path must name a relative file or directory");
    bad=graph;
    bad.generators[1].order_only={"."};
    rejects(bad,22,"generated action path must name a relative file or directory");
    assert(graph.data()==output);
}
