// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    auto graph=[&](const string& profile,int first,int second) {
        Graph g; g.profile=profile;
        Target target; target.name="probe"; target.kind="app"; target.output="probe";
        target.origin={"CMakeLists.txt",1,1};
        target.units={{"main.cpp",target.origin,{},false}};
        target.tests={{"first",{"1"},0,{"local"},{"CMakeLists.txt",first,2}},
                      {"second",{"2"},0,{},{"sub/CMakeLists.txt",second,5}}};
        g.targets.emplace("probe",target); g.roots={"probe"};
        return g.data();
    };
    const auto release=graph("Release",13,23), debug=graph("Debug",8,18);
    Json receipt=Json::object();
    for(const auto& profile : {release,debug}) {
        const auto name=profile.at("name").get<string>();
        for(const auto& test:profile.at("targets").at(0).at("tests"))
            record_candidate_test(receipt,"probe/"+test.at("name").get<string>(),test,"probe",name);
    }
    // Inspect actual production receipt state against the projected source
    // locations, including file, line and column, in reverse profile order.
    assert(receipt.size()==2);
    for(size_t index=0; index<2; ++index) {
        const auto& a=release.at("targets").at(0).at("tests").at(index);
        const auto& b=debug.at("targets").at(0).at("tests").at(index);
        const auto& row=receipt.at("probe/"+a.at("name").get<string>());
        assert(row.at("origin")==a.at("origin"));
        assert(row.at("origins")==Json({{"Release",a.at("origin")},{"Debug",b.at("origin")}}));
        for(auto field:{"name","arguments","labels","timeout"}) assert(row.at(field)==a.at(field));
    }
    const auto& repeated=debug.at("targets").at(0).at("tests").at(0);
    record_candidate_test(receipt,"probe/first",repeated,"probe","Debug");
    assert(receipt.at("probe/first").at("origins").size()==2);
}
