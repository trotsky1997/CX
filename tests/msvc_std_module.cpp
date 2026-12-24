// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_std_module.hpp"
#include <algorithm>
#include <cstdlib>
using namespace cx;
namespace {
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
bool argument(const Json& action,const string& value) { const auto args=action.at("arguments").get<Strings>(); return std::find(args.begin(),args.end(),value)!=args.end(); }
template<class F> void rejects(F operation) { bool failed=false; try { operation(); } catch (...) { failed=true; } require(failed); }
}
int main() {
    const auto root=fs::absolute(path("std-module-plan-fixture"));
    Json descriptor{{"format","cx-msvc-toolchain/1"},{"family","msvc"},{"target","arm64"},{"toolsetVersion","14.40"},{"sdkVersion","10.0.22621"},
        {"tools",{{"cl","C:/selected-vs/cl.exe"}}},{"capabilities",{{"cxx23Preview",false},{"sourceDependencies",true}}}};
    Json request{{"directory",u8(root)},{"moduleSourceDirectory","toolchain/modules"},{"stdIxx","toolchain/modules/std.ixx"},
        {"stdCompatIxx","toolchain/modules/std.compat.ixx"},{"configuration","dev"},{"runtime","MDd"},{"outputDirectory","out"},
        {"unitTemplate",{{"defines",Json::array({"_ITERATOR_DEBUG_LEVEL=2"})},{"debug",true}}}};
    const auto plan=msvc::std_module_plan(descriptor,request);
    require(plan.at("format")=="cx-msvc-std-module-plan/1" && plan.at("actions").size()==2 && plan.at("units").size()==2);
    require(plan.at("identity").at("target")=="arm64" && plan.at("identity").at("runtime")=="MDd" && plan.at("identity").at("standard")=="latest");
    const auto& standard=plan.at("actions")[0]; const auto& compat=plan.at("actions")[1];
    require(standard.at("program")==descriptor.at("tools").at("cl"));
    require(argument(standard,"/std:c++latest") && argument(standard,"/MDd") && argument(standard,"/interface") && argument(standard,"/D_ITERATOR_DEBUG_LEVEL=2"));
    require(compat.at("metadata").at("module").at("references").at("std")==plan.at("exports")[0].at("ifc"));
    require(std::find(compat.at("inputs").begin(),compat.at("inputs").end(),plan.at("exports")[0].at("ifc"))!=compat.at("inputs").end());
    const auto ifc=plan.at("exports")[0].at("ifc").get<string>();
    for (const auto& component:Strings{"14.40","10.0.22621","arm64","MDd","dev","latest"}) require(ifc.find(component)!=string::npos);
    require(plan.at("exports")[1].at("name")=="std.compat");
    auto only=request; only.erase("stdCompatIxx"); require(msvc::std_module_plan(descriptor,only).at("actions").size()==1);
    only=request; only["modules"]=Json::array({"std.compat"}); require(msvc::std_module_plan(descriptor,only).at("actions").size()==2);
    auto preview=request; preview["standard"]=23; rejects([&]{(void)msvc::std_module_plan(descriptor,preview);});
    auto supported=descriptor; supported["capabilities"]["cxx23Preview"]=true;
    require(argument(msvc::std_module_plan(supported,preview).at("actions")[0],"/std:c++23preview"));
    auto bad=request; bad["standard"]=20; rejects([&]{(void)msvc::std_module_plan(descriptor,bad);});
    bad=request; bad["runtime"]="foreign-crt"; rejects([&]{(void)msvc::std_module_plan(descriptor,bad);});
    bad=request; bad["stdCompatIxx"]=bad.at("stdIxx"); rejects([&]{(void)msvc::std_module_plan(descriptor,bad);});
    bad=request; bad["availableFiles"]=Json::array({"toolchain/modules/std.ixx"}); rejects([&]{(void)msvc::std_module_plan(descriptor,bad);});
    auto old=descriptor; old["toolsetVersion"]="14.34"; rejects([&]{(void)msvc::std_module_plan(old,request);});
}
