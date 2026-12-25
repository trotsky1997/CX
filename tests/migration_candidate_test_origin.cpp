// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    Target target; target.name="probe"; target.kind="app"; target.output="probe";
    target.origin={"CMakeLists.txt",1,1};
    target.units={{"main.cpp",target.origin,{},false}};
    target.tests={{"same",{"7"},12,{"fast"},{"CMakeLists.txt",10,2}}};
    const auto debug=target.data().at("tests").at(0);
    target.tests[0].origin={"CMakeLists.txt",19,4};
    const auto release=target.data().at("tests").at(0);
    Json tests=Json::object();
    record_candidate_test(tests,"probe",debug,"probe","Debug");
    record_candidate_test(tests,"probe",release,"probe","Release");
    assert(tests.size()==1 && tests.at("probe").at("name")=="same");
    assert(tests.at("probe").at("arguments")==Json::array({"7"}));
    assert(tests.at("probe").at("labels")==Json::array({"fast"}));
    assert(tests.at("probe").at("timeout")==12);
    for(auto field:{"name","arguments","labels","timeout"}) {
        auto changed=release;
        if(string(field)=="name") changed[field]="different";
        else if(string(field)=="timeout") changed[field]=13;
        else changed[field]=Json::array({"different"});
        bool rejected=false;
        try {record_candidate_test(tests,"probe",changed,"probe","Other");}
        catch(const internal::Failure& e) {
            assert(e.code=="migration-blocked");
            assert(string(e.what()).find("test contract changes between configurations")!=string::npos);
            rejected=true;
        }
        assert(rejected && !tests.at("probe").at("origins").contains("Other"));
    }
}
