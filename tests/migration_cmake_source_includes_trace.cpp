// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Target target; target.name="probe"; target.kind="app"; target.output="probe";
    target.origin={"CMakeLists.txt",7,1};
    target.common.includes={"target-inc","common-inc"}; target.common.defines={"KEEP=1"};
    target.common.system={"system-inc"};
    Usage first;
    first.includes={"local-inc","raw-after"}; first.defines={"SOURCE=2"};
    target.units={{"a.cpp",{"CMakeLists.txt",7,10},first,false},
                  {"b.cpp",{"CMakeLists.txt",7,20},{},false}};
    prioritize_source_includes(target,{{"a.cpp",{"local-inc"}}});
    Graph graph; graph.profile="Debug"; graph.targets.emplace("probe",target); graph.roots={"probe"};
    const auto row=graph.data().at("targets").at(0);
    const auto& native=row.at("config").at("native");
    // Observe the actual native projection consumed by the manifest/compile
    // layer: no shared normal include prefix, complete ordered per-file lists.
    assert(!native.at("common").contains("includes"));
    assert(native.at("common").at("systemIncludes")==Json::array({"system-inc"}));
    assert(native.at("common").at("defines")==Json::array({"KEEP=1"}));
    assert(native.at("perFile").at("a.cpp").at("includes")==Json::array({"local-inc","target-inc","common-inc","raw-after"}));
    assert(native.at("perFile").at("a.cpp").at("defines")==Json::array({"SOURCE=2"}));
    assert(native.at("perFile").at("b.cpp").at("includes")==Json::array({"target-inc","common-inc"}));
    assert(row.at("sources").at(0).at("origin")==target.units[0].origin.data());
    assert(row.at("sources").at(1).at("origin")==target.units[1].origin.data());
}
