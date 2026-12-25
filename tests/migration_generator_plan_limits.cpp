// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    auto make=[](const string& id,int line) {
        GeneratorAction a; a.id=id; a.program="fixture-tool"; a.origin={"CMakeLists.txt",line,3};
        a.always=true; return a;
    };
    Graph count;
    for(int i=0;i<256;++i) count.generators.push_back(make("step"+std::to_string(i),i+1));
    assert(count.data().at("generators").at("actions").size()==256);
    Target consumer; consumer.kind="app"; consumer.name="viewer"; consumer.output="viewer";
    consumer.origin={"CMakeLists.txt",300,3};
    consumer.units={{"main.cpp",consumer.origin,{},false}};
    consumer.generators=count.generators; count.targets.emplace("viewer",consumer);
    assert(count.data().at("targets")[0].at("config").at("native").at("generators").at("actions").size()==256);
    auto a=make("a",11), b=make("b",22);
    a.arguments=Strings(4096,"argument");
    a.inputs=Strings(4096,"input.txt");
    a.order_only=Strings(4096,"ready");
    b.inputs=Strings(4096,"other.txt");
    b.depends_on=Strings(4096,"a");
    for(int i=0;i<4096;++i) a.outputs.push_back("gen/file"+std::to_string(i));
    Graph full; full.generators={a,b};
    auto rows=full.data().at("generators").at("actions");
    assert(rows[0].at("arguments").size()==4096 && rows[0].at("outputs").size()==4096);
    assert(rows[0].at("inputs").size()+rows[1].at("inputs").size()==8192);
    assert(rows[0].at("orderOnly").size()==4096 && rows[1].at("dependsOn").size()==4096);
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
    auto too_many=count;
    too_many.generators.push_back(make("step256",257));
    rejects(too_many,257,"generated action plan exceeds the 256-action limit");
    auto too_many_target=count;
    too_many_target.targets.at("viewer").generators.push_back(make("step256",257));
    rejects(too_many_target,257,"generated action plan exceeds the 256-action limit");
    auto bad=full;
    bad.generators[0].arguments.push_back("extra");
    rejects(bad,11,"generated action arguments exceeds the 4096-entry limit");
    bad=full;
    bad.generators[0].inputs.push_back("extra");
    rejects(bad,11,"generated action inputs exceeds the 4096-entry limit");
    bad=full;
    bad.generators[0].outputs.push_back("gen/extra");
    rejects(bad,11,"generated action outputs exceeds the 4096-entry limit");
    bad=full;
    bad.generators[0].order_only.push_back("extra");
    rejects(bad,11,"generated action orderOnly exceeds the 4096-entry limit");
    bad=full;
    bad.generators[1].depends_on.push_back("a");
    rejects(bad,22,"generated action dependsOn exceeds the 4096-entry limit");
    bad=full;
    auto c=make("c",33); c.inputs={"extra"};
    bad.generators.push_back(c);
    rejects(bad,33,"generated action plan exceeds the 8192-input limit");
    bad=full;
    bad.generators[1].outputs={"gen/extra"};
    rejects(bad,22,"generated action plan exceeds the 4096-output limit");
}
