// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include <algorithm>
#include <cassert>
using namespace cx;
int main() {
    const auto root=fs::absolute(path("local-partitions")).lexically_normal();
    Json tools{{"format","cx-msvc-toolchain/1"},{"family","msvc"},{"target","x64"},
        {"toolsetVersion","14.40"},{"sdkVersion","10.0"},{"tools",{{"cl",u8(root/"cl.exe")}}}};
    Json request{{"directory",u8(root)},{"outputDirectory",u8(root/"out")},
        {"standard",20},{"runtime","MDd"},{"configuration","dev"},
        {"units",Json::array({
            {{"id","a-primary"},{"name","demo"},{"interface",true},{"source","primary.cppm"},{"object","primary.obj"},{"imports",Strings{":detail"}}},
            {{"id","b-consumer"},{"source","main.cpp"},{"object","main.obj"},{"imports",Strings{"demo"}}},
            {{"id","z-detail"},{"name","demo:detail"},{"interface",false},{"source","detail.cppm"},{"object","detail.obj"},{"imports",Json::array()}}
        })}};
    const auto plan=msvc::module_actions(tools,request);
    assert(plan.at("actions").size()==3);
    const auto& partition=plan.at("actions")[0];
    const auto& primary=plan.at("actions")[1];
    assert(partition.at("metadata").at("moduleName")=="demo:detail");
    assert(primary.at("metadata").at("moduleName")=="demo");
    assert(std::find(partition.at("arguments").begin(),partition.at("arguments").end(),Json("/internalPartition"))!=partition.at("arguments").end());
    const auto ifc=partition.at("metadata").at("module").at("ifc");
    assert(primary.at("metadata").at("module").at("references").at("demo:detail")==ifc);
    assert(plan.at("actions")[2].at("metadata").at("source")==u8(root/"main.cpp"));
}
