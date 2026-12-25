// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Target target; target.name="probe"; target.kind="app"; target.output="probe";
    target.origin={"CMakeLists.txt",5,1};
    const Location command{"CMakeLists.txt",9,1}, config{"CMakeLists.txt",11,1}, file{"CMakeLists.txt",15,3};
    // Observe actual validated projection from language-wide flags then
    // configuration raw flags, with a separate source raw flag sequence.
    apply_compile_definition(target.common,"VALUE=1",command,true);
    apply_compile_definition(target.common,"OTHER=3",command,true);
    apply_compile_definition(target.common,"VALUE=2",config,true);
    apply_compile_definition(target.common,"VALUE=1",config,true);
    Usage per;
    apply_compile_definition(per,"LOCAL=9",file,true);
    apply_compile_definition(per,"LOCAL=8",file,true);
    apply_compile_definition(per,"LOCAL=9",file,true);
    target.units={{"main.cpp",target.origin,per,false}};
    Graph graph; graph.profile="Debug"; graph.targets.emplace("probe",target); graph.roots={"probe"};
    const auto row=graph.data().at("targets").at(0);
    const auto& native=row.at("config").at("native");
    assert(native.at("common").at("defines")==Json::array({"VALUE=1","OTHER=3","VALUE=2","VALUE=1"}));
    assert(native.at("perFile").at("main.cpp").at("defines")==Json::array({"LOCAL=9","LOCAL=8","LOCAL=9"}));
    assert(row.at("sources").at(0).at("origin")==target.origin.data());
}
