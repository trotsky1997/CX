// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    auto make=[](const char* id,int line) {
        GeneratorAction a; a.id=id; a.program="fixture-tool";
        a.outputs={string(id)+".hpp"}; a.origin={"CMakeLists.txt",line,3}; return a;
    };
    auto a=make("a",11), b=make("b",22), c=make("c",33), d=make("d",44);
    a.depends_on={"b"};
    a.inputs={"c.hpp","ordinary.txt"};
    b.order_only={"d.hpp","ordinary-directory"};
    c.depends_on={"d"};
    c.inputs={"d.hpp"}; // same explicit + inferred edge is harmless.
    d.inputs={"d.hpp"}; // own output alone does not infer a self dependency.
    Graph graph; graph.generators={a,b,c,d};
    auto result=graph.data();
    assert(result.at("generators").at("actions")[0].at("id")=="a");
    assert(result.at("generators").at("actions")[0].at("dependsOn")==Json::array({"b"}));
    assert(result.at("generators").at("actions")[3].at("inputs")==Json::array({"d.hpp"}));
    auto reordered=graph;
    std::reverse(reordered.generators.begin(),reordered.generators.end());
    assert(reordered.data().at("generators").at("actions")[0].at("id")=="d");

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
    bad.generators[1].depends_on={"a"};
    rejects(bad,22,"generated action dependency cycle at b -> a");
    bad=graph;
    bad.generators[3].inputs.push_back("a.hpp");
    rejects(bad,44,"generated action dependency cycle at d -> a");
    bad=graph;
    bad.generators[0].depends_on={"a"};
    rejects(bad,11,"generated action dependency cycle at a -> a");
    bad=graph;
    bad.generators[3].order_only={"b.hpp"};
    rejects(bad,44,"generated action dependency cycle at d -> b");
    bad=graph;
    auto x=make("x",55), y=make("y",66);
    x.inputs={"y.hpp"}; y.order_only={"x.hpp"};
    bad.generators.push_back(x); bad.generators.push_back(y);
    rejects(bad,66,"generated action dependency cycle at y -> x");
    assert(graph.data()==result);
}
