// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_header_units.hpp"
#include <algorithm>
#include <cstdlib>
using namespace cx;
namespace {
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
bool argument(const Json& action,const string& value) { const auto args=action.at("arguments").get<Strings>(); return std::find(args.begin(),args.end(),value)!=args.end(); }
template<class F> void rejects(F operation) { bool failed=false; try { operation(); } catch (...) { failed=true; } require(failed); }
}
int main() {
    const auto root=fs::absolute(path("header-unit-plan-fixture"));
    Json descriptor{{"format","cx-msvc-toolchain/1"},{"family","msvc"},{"target","x86"},{"toolsetVersion","14.40"},{"sdkVersion","10.0.22621"},
        {"tools",{{"cl","C:/selected-vs/cl.exe"}}}};
    Json request{{"directory",u8(root)},{"outputDirectory","out"},{"configuration","release"},{"runtime","MT"},{"standard",20},
        {"unitTemplate",{{"defines",Json::array({"PROJECT_MODE=1"})}}},
        {"units",Json::array({
            {{"name","project"},{"kind","quote"},{"header","include/project.hpp"},{"imports",Json::array({"vector"})}},
            {{"name","vector"},{"kind","angle"},{"header","vector"},{"path","toolchain/include/vector"}}})}};
    const auto plan=msvc::header_unit_plan(descriptor,request);
    require(plan.at("actions").size()==2 && plan.at("exports").size()==2);
    const auto& vector=plan.at("actions")[0]; const auto& project=plan.at("actions")[1];
    require(vector.at("metadata").at("headerUnitName")=="vector" && project.at("metadata").at("headerUnitName")=="project");
    require(vector.at("format")=="cx-msvc-action/1" && vector.at("program")==descriptor.at("tools").at("cl"));
    require(argument(vector,"/exportHeader") && argument(vector,"/MT") && argument(vector,"/std:c++20") && argument(vector,"/DPROJECT_MODE=1"));
    require(!argument(vector,"/TP") && argument(project,"/headerUnit:angle"));
    const auto material=plan.at("exports")[0];
    require(argument(project,material.at("path").get<string>()+"="+material.at("ifc").get<string>()));
    require(std::find(project.at("inputs").begin(),project.at("inputs").end(),material.at("ifc"))!=project.at("inputs").end());
    require(vector.at("outputs").size()==2 && material.at("abi").at("target")=="x86" && material.at("abi").at("standard")==20);
    auto check=request; check["syntaxOnly"]=true;
    const auto prerequisite=msvc::header_unit_plan(descriptor,check).at("actions")[0];
    require(prerequisite.at("kind")=="compile" && prerequisite.at("metadata").at("modulePrerequisite")==true);
    auto bad=request; bad["units"][1].erase("path"); rejects([&]{(void)msvc::header_unit_plan(descriptor,bad);});
    bad=request; bad["units"][0]["imports"]=Json::array({"missing"}); rejects([&]{(void)msvc::header_unit_plan(descriptor,bad);});
    bad=request; bad["units"][1]["imports"]=Json::array({"project"}); rejects([&]{(void)msvc::header_unit_plan(descriptor,bad);});
    bad=request; bad["standard"]=17; rejects([&]{(void)msvc::header_unit_plan(descriptor,bad);});
    bad=request; bad["units"][0]["header"]="\"project.hpp\""; rejects([&]{(void)msvc::header_unit_plan(descriptor,bad);});
    bad=request; bad["units"]=Json::array({{{"name","a.b"},{"kind","quote"},{"header","a.hpp"}},{{"name","a/b"},{"kind","quote"},{"header","b.hpp"}}});
    rejects([&]{(void)msvc::header_unit_plan(descriptor,bad);});
    auto old=descriptor; old["toolsetVersion"]="14.28"; rejects([&]{(void)msvc::header_unit_plan(old,request);});
}
