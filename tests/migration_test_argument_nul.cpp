// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt",19,3};
    const Location first{"CMakeLists.txt",22,5};
    const Location second{"CMakeLists.txt",25,7};
    Target target; target.name="probe"; target.kind="app"; target.output="probe";
    target.origin=origin; target.units={{"probe.cpp",origin,{},false}};
    const Strings args={"","one two","--key=value","literal;value"};
    Test a{"first",args,0,{},first};
    Test b{"second",{},0,{},second};
    target.tests={b};
    assert(!target.config().at("native").contains("arguments"));
    target.tests={a};
    assert(target.config().at("native").at("arguments")==Json(args));
    target.tests={a,b};
    auto n=target.config().at("native").at("tests");
    assert(n[0].at("arguments")==Json(args) && !n[1].contains("arguments"));
    assert(target.data().at("tests")[0].at("arguments")==Json(args));
    auto rejects=[&](const Target& specimen,int line,int column,bool report) {
        bool rejected=false;
        try { if(report) (void)specimen.data(); else (void)specimen.config(); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-test");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==line &&
                   d.at("column")==column && d.at("message")=="test argument must not contain embedded NUL");
            rejected=true;
        }
        assert(rejected);
    };
    auto bad=target;
    bad.tests[0].args.push_back(string("x\0y",3));
    rejects(bad,22,5,false);
    bad=target;
    bad.tests[1].args={string("\0",1)};
    rejects(bad,25,7,true);
    bad=target;
    bad.tests={b}; bad.tests[0].args={"ordinary",string("x\0",2)};
    rejects(bad,25,7,false);
    assert(target.config().at("native").at("tests")==n);
}
