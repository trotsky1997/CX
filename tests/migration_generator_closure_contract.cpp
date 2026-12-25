// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    auto make_action = [](const char* id,int line) {
        GeneratorAction a;
        a.id = id; a.program = "fixture-tool"; a.outputs = {string(id)+".hpp"};
        a.origin = {"CMakeLists.txt",line,3};
        return a;
    };
    auto make_target = [](const char* id) {
        Target t; t.name=id; t.kind="app"; t.output=id;
        t.origin={"CMakeLists.txt",5,3}; t.units={{string(id)+".cpp",t.origin,{},false}};
        return t;
    };
    auto first = make_action("prepare",11);
    auto second = make_action("header",22);
    second.depends_on = {"prepare"};
    second.inputs = {"prepare.hpp"};
    second.order_only = {"scratch"}; // file/directory paths, not action IDs.
    auto unused = make_action("aux",33);
    Graph graph;
    graph.generators = {first,second,unused};
    auto a = make_target("a");
    auto b = make_target("b");
    a.generators = {second,first}; // declaration order need not be topological.
    b.generators = {first};
    graph.targets = {{"a",a},{"b",b}};
    graph.roots = {"a","b"};
    const auto result = graph.data();
    assert(result.at("generators").at("actions").size()==3);
    auto av = result.at("targets")[0].at("config").at("native").at("generators").at("actions");
    assert(av.size()==2 && av[0].at("id")=="header" && av[1].at("id")=="prepare");
    assert(av[0].at("orderOnly")==Json::array({"scratch"}));
    assert(result.at("targets")[1].at("config").at("native").at("generators").at("actions")[0].at("id")=="prepare");
    auto empty = graph;
    empty.targets.at("a").generators.clear();
    empty.targets.at("b").generators.clear();
    assert(!empty.data().at("targets")[0].at("config").at("native").contains("generators"));

    auto rejects = [&](const Graph& specimen,int line,const char* msg) {
        bool rejected = false;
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
    auto bad = graph;
    bad.generators[2].id.clear();
    rejects(bad,33,"generated action id must not be empty");
    bad = graph;
    bad.generators[2].id = "prepare";
    rejects(bad,33,"duplicate generated action id prepare");
    bad = graph;
    bad.generators[1].depends_on = {"missing"};
    rejects(bad,22,"generated action dependency is absent from its plan: missing");
    bad = graph;
    bad.targets.at("a").generators = {second};
    rejects(bad,22,"generated action dependency is absent from its plan: prepare");
    bad = graph;
    bad.targets.at("b").generators.push_back(first);
    rejects(bad,11,"duplicate generated action id prepare");
    bad = graph;
    bad.targets.at("b").generators = {make_action("outside",44)};
    rejects(bad,44,"target generated action is absent from the graph: outside");
    assert(graph.data()==result);
}
