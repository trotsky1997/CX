// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    GeneratorAction before;
    before.id="before"; before.program="prepare-fixture"; before.outputs={"a.dat"};
    before.origin={"CMakeLists.txt",11,3};
    GeneratorAction action;
    action.id="generate"; action.program="fixture-tool"; action.arguments={"--input","a.dat"};
    action.directory="."; action.depfile="b.d"; action.inputs={"a.dat"}; action.outputs={"b.hpp"};
    action.depends_on={"before"}; action.order_only={"scratch"};
    action.environment={{"MODE","local"}}; action.always=false; action.restat=true;
    action.origin={"CMakeLists.txt",22,3};
    action.provenance={{"note","represented"}};
    Graph graph;
    graph.generators={before,action};
    Target target; target.name="viewer"; target.kind="app"; target.output="viewer";
    target.origin={"CMakeLists.txt",5,3}; target.units={{"viewer.cpp",target.origin,{},false}};
    target.generators={before,action};
    graph.targets.emplace("viewer",target); graph.roots={"viewer"};
    auto result=graph.data();
    auto embedded=result.at("targets")[0].at("config").at("native").at("generators").at("actions");
    assert(embedded==result.at("generators").at("actions"));
    auto notes=graph;
    notes.targets.at("viewer").generators[1].provenance={{"note","target attachment"}};
    notes.targets.at("viewer").generators[1].origin={"CMakeLists.txt",24,5};
    auto metadata=notes.data().at("targets")[0].at("config").at("native").at("generators").at("actions")[1];
    assert(metadata.at("provenance").at("note")=="target attachment");
    assert(metadata.at("origin").at("line")==24);

    auto rejects=[&](auto modify) {
        auto bad=graph;
        auto& entry=bad.targets.at("viewer").generators[1];
        entry.origin={"CMakeLists.txt",24,5};
        modify(entry);
        bool rejected=false;
        try { (void)bad.data(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==24 &&
                   d.at("column")==5);
            assert(d.at("message")=="target generated action differs from the represented graph action: generate");
            rejected=true;
        }
        assert(rejected);
    };
    rejects([](auto& a){a.program="other-fixture";});
    rejects([](auto& a){a.arguments.push_back("--different");});
    rejects([](auto& a){a.directory="sub";});
    rejects([](auto& a){a.depfile="other.d";});
    rejects([](auto& a){a.inputs.push_back("extra.dat");});
    rejects([](auto& a){a.outputs.push_back("extra.hpp");});
    rejects([](auto& a){a.depends_on.clear();});
    rejects([](auto& a){a.order_only.push_back("other-dir");});
    rejects([](auto& a){a.environment["MODE"]="different";});
    rejects([](auto& a){a.always=true;});
    rejects([](auto& a){a.restat=false;});
    assert(graph.data()==result);
}
