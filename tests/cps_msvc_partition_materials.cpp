// SPDX-License-Identifier: Apache-2.0
#include "cps_msvc_modules.hpp"
#include "msvc_backend.hpp"
#include <cassert>
using namespace cx;
int main() {
    Temp arena;
    const auto root=fs::absolute(arena.dir).lexically_normal();
    fs::create_directories(root/"ifc");
    write(root/"ifc/core.ifc","explicit IFC fixture");
    write(root/"ifc/detail.ifc","explicit partition fixture");
    Json abi{{"family","msvc"},{"target","x64"},{"toolsetVersion","14.40"},{"sdkVersion","10.0"},
        {"runtime","MDd"},{"configuration","dev"},{"standard",20}};
    Json metadata{{"format","cx-cps-msvc-modules/1"},{"modules",Json::array({
        {{"name","demo.core"},{"ifc","@prefix@/ifc/core.ifc"},{"imports",Strings{":detail"}},{"abi",abi}},
        {{"name","demo.core:detail"},{"kind","partition"},{"ifc","@prefix@/ifc/detail.ifc"},{"imports",Json::array()},{"abi",abi}}
    })}};
    write(root/"modules.json",metadata.dump());
    Json attrs{{"type","interface"},{"cpp_module_metadata",{{"path","@prefix@/modules.json"},
        {"identity",{{"target","windows-x64-msvc"},{"compiler","msvc"},{"toolset","14.40"},{"crt","MDd"},{"configuration","Debug"}}}}},
        {"file_sets",Json::array({{{"type","embeds"},{"root","@prefix@/ifc"},{"files",Strings{"core.ifc","detail.ifc"}}}})}};
    Json row{{"descriptor",u8(root/"Demo.cps")},{"package","Demo"},{"version","1.0"},
        {"component","core"},{"configuration","Debug"},{"attributes",attrs},{"compile",true}};
    Json material{{"descriptor",u8(root/"Demo.cps")},{"prefix",u8(root)},{"component","core"},
        {"configuration","Debug"},{"version","1.0"}};
    Plan plan; plan.root=root; plan.target=machine("windows-x64-msvc");
    Node owner{"app","app",root,false,Json::object(),{"installed"},{}};
    Node dependency{"installed","Demo",root,false,{{"installedCps",{
        {"selected",Json::array({row})},{"material",{{"selected",Json::array({material})}}}
    }}},{},{}};
    plan.nodes.emplace(owner.id,owner); plan.nodes.emplace(dependency.id,dependency);
    Json tools{{"format","cx-msvc-toolchain/1"},{"family","msvc"},{"target","x64"},
        {"toolsetVersion","14.40"},{"sdkVersion","10.0"},{"tools",{{"cl",u8(root/"cl.exe")}}}};
    const auto installed=cps_msvc_module_materials(plan,owner,tools,abi);
    assert(installed.at("externalModules").size()==2);
    Json project{{"directory",u8(root)},{"outputDirectory",u8(root/"out")},
        {"standard",20},{"runtime","MDd"},{"configuration","dev"},
        {"externalModules",installed.at("externalModules")},
        {"units",Json::array({{{"id","consumer"},{"source",u8(root/"main.cpp")},{"object",u8(root/"main.obj")},
            {"imports",Strings{"demo.core"}},{"cpsModuleMetadata",installed.at("metadataFiles")}}})}};
    const auto actions=msvc::module_actions(tools,project);
    const auto& compile=actions.at("actions").front();
    assert(compile.at("metadata").at("module").at("referenceOrder")==Json(Strings{"demo.core:detail","demo.core"}));
    metadata["modules"][0]["imports"]=Strings{"other:detail"};
    write(root/"modules.json",metadata.dump());
    bool foreign=false; try { cps_msvc_module_materials(plan,owner,tools,abi); }
    catch(const internal::Failure&) { foreign=true; }
    assert(foreign);
    metadata["modules"][0]["imports"]=Strings{":detail"}; write(root/"modules.json",metadata.dump());
    plan.nodes.at("installed").cfg["installedCps"]["selected"][0]["attributes"]["file_sets"][0]["files"]=Strings{"core.ifc"};
    bool undeclared=false; try { cps_msvc_module_materials(plan,owner,tools,abi); }
    catch(const internal::Failure&) { undeclared=true; }
    assert(undeclared);
}
