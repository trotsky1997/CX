// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Target target; target.name="probe"; target.kind="app"; target.output="probe";
    target.origin={"CMakeLists.txt",1,1}; target.units={{"main.cpp",target.origin,{},false}};
    target.tests={{"alpha",{"1"},8,{},{"CMakeLists.txt",7,3}},
                  {"beta",{"2"},9,{},{"CMakeLists.txt",8,3}}};
    apply_test_labels(target.tests[0],"fast",false);
    apply_test_labels(target.tests[0],"local;with space",true);
    apply_test_labels(target.tests[0],"",true);
    apply_test_labels(target.tests[1],"previous",false);
    apply_test_labels(target.tests[1],"slow",false);
    apply_test_labels(target.tests[1],"local",true);
    Graph graph; graph.profile="Debug"; graph.targets.emplace("probe",target); graph.roots={"probe"};
    const auto row=graph.data().at("targets").at(0);
    const auto& native=row.at("config").at("native").at("tests");
    const auto& source=row.at("tests");
    Json receipt=Json::object();
    for(const auto& test:source)
        record_candidate_test(receipt,"probe/"+test.at("name").get<string>(),test,"probe","Debug");
    // Observe actual projected invocation tags and candidate receipt state,
    // with exact list identity/order, other execution fields and origin.
    assert(native.size()==2 && receipt.size()==2);
    assert(native[0].at("tags")==Json::array({"fast","local","with space"}));
    assert(native[1].at("tags")==Json::array({"slow","local"}));
    for(size_t i=0;i<2;++i) {
        const auto& invocation=native.at(i);
        const auto& test=source.at(i);
        const auto& evidence=receipt.at("probe/"+test.at("name").get<string>());
        assert(invocation.at("tags")==evidence.at("labels"));
        assert(invocation.at("arguments")==evidence.at("arguments"));
        assert(invocation.at("timeout")==evidence.at("timeout"));
        assert(evidence.at("origins").at("Debug")==test.at("origin"));
    }
}
