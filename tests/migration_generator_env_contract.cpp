// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    GeneratorAction action;
    action.id="generate"; action.program="fixture-tool"; action.outputs={"gen/output.hpp"};
    action.origin={"CMakeLists.txt",22,3};
    Graph graph; graph.generators={action};
    auto check=[&](const Variables& env) {
        graph.generators[0].environment=env;
        auto row=graph.data().at("generators").at("actions")[0];
        assert(row.at("environment")==Json(env));
        assert(row.at("program")==action.program);
    };
    check({});
    check({{"EMPTY",""},{"MODE","sample value"},{"TEXT","a=b"}});
    Variables limit;
    for (int i=0;i<128;++i) limit["K"+std::to_string(i)]="v";
    check(limit);
    auto rejects=[&](const Variables& env,const char* msg) {
        auto bad=graph;
        bad.generators[0].environment=env;
        bool rejected=false;
        try { (void)bad.data(); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==22 &&
                   d.at("column")==3 && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected);
    };
    const char* shape="generated action environment requires nonempty names and control-free strings";
    rejects({{"","v"}},shape);
    rejects({{"KEY\n","v"}},shape);
    rejects({{string("KEY\0X",5),"v"}},shape);
    rejects({{"KEY","a\r"}},shape);
    rejects({{"KEY","a\t"}},shape);
    rejects({{"KEY",string("a\x7f",2)}},shape);
    rejects({{"KEY",string("a\0b",3)}},shape);
    limit["OVER"]="v";
    rejects(limit,"generated action environment exceeds the 128-entry limit");
}
