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
    Test a{"Smoke Test",{"--fixture"},0,{},first};
    Test b{"smoke test",{},0,{},second};
    target.tests={a};
    assert(target.config().at("native").at("label")==a.label);
    target.tests={a,b};
    auto n=target.config().at("native").at("tests");
    assert(n[0].at("label")==a.label && n[1].at("label")==b.label);
    assert(target.data().at("tests")[1].at("name")==b.label);
    b.label="suite:case";
    target.tests={a,b};
    assert(target.config().at("native").at("tests")[1].at("label")=="suite:case");
    b.label="case\\part";
    target.tests={b};
    assert(target.config().at("native").at("label")=="case\\part");
    auto rejects=[&](const string& name,bool report,const char* msg) {
        auto bad=target;
        bad.tests={a,{name,{},0,{},second}};
        bool rejected=false;
        try { if(report) (void)bad.data(); else (void)bad.config(); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-test");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==25 &&
                   d.at("column")==7 && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected);
    };
    const char* msg="test name cannot contain slash, line breaks or embedded NUL";
    rejects("group/case",false,msg);
    rejects("group\r",true,msg);
    rejects("case\n",false,msg);
    rejects(string("a\0b",3),true,msg);
    rejects("",false,"test name must not be empty");
    rejects(a.label,true,"duplicate test name Smoke Test");
}
