// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_backend.hpp"
#include "../src/backend_extensions.hpp"
#include "../src/msvc_header_units.hpp"
#include <algorithm>
#include <cstdlib>
using namespace cx;
namespace {
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
bool argument(const Json& action,const string& value) { const auto args=action.at("arguments").get<Strings>(); return std::find(args.begin(),args.end(),value)!=args.end(); }
template<class F> void rejects(F operation) { bool failed=false; try { operation(); } catch (...) { failed=true; } require(failed); }
const Json& named(const Json& actions,const string& field,const string& value) {
    for (const auto& action:actions) if (action.value("metadata",Json::object()).value(field,string{})==value) return action;
    std::abort();
}
}
int main() {
    const auto root=fs::absolute(path("module-import-graph-fixture"));
    Json descriptor{{"format","cx-msvc-toolchain/1"},{"family","msvc"},{"target","x64"},{"toolsetVersion","14.40"},{"sdkVersion","10.0.22621"},
        {"tools",{{"cl","C:/selected-vs/cl.exe"},{"link","C:/selected-vs/link.exe"},{"lib","C:/selected-vs/lib.exe"}}}};
    Json headers=Json::array({{{"name","base"},{"kind","quote"},{"header","headers/base.hpp"}},
        {{"name","value"},{"kind","quote"},{"header","headers/value.hpp"},{"imports",Json::array({"base"})}}});
    Json common{{"directory",u8(root)},{"outputDirectory",u8(root/"out")},{"runtime","MDd"},{"configuration","dev"},{"standard","latest"}};
    auto header_request=common; header_request["units"]=headers;
    const auto material=msvc::header_unit_plan(descriptor,header_request);
    Json modules=common;
    modules["headerUnits"]=headers;
    modules["standardLibrary"]={{"moduleSourceDirectory","toolchain/modules"},{"stdIxx","toolchain/modules/std.ixx"},{"stdCompatIxx","toolchain/modules/std.compat.ixx"}};
    modules["units"]=Json::array({
        {{"id","std-consumer"},{"source","std_main.cpp"},{"object","out/std-main.obj"},{"imports",Json::array({"std.compat"})}},
        {{"id","header-consumer"},{"source","header_main.cpp"},{"object","out/header-main.obj"},{"imports",Json::array()},{"headerUnits",material.at("exports")}}});
    const auto planned=msvc::module_actions(descriptor,modules);
    require(planned.at("actions").size()==6);
    const auto& std_action=named(planned.at("actions"),"moduleName","std");
    const auto& compat=named(planned.at("actions"),"moduleName","std.compat");
    const auto& consumer=named(planned.at("actions"),"moduleUnitId","std-consumer");
    require(argument(std_action,"/interface") && argument(compat,"/reference"));
    require(consumer.at("metadata").at("module").at("references").contains("std"));
    require(consumer.at("metadata").at("module").at("references").contains("std.compat"));
    const auto& header=named(planned.at("actions"),"moduleUnitId","header-consumer");
    require(argument(header,"/headerUnit:quote") && header.at("metadata").at("module").at("headerUnits").size()==2);
    auto checked=modules; checked["syntaxOnly"]=true;
    const auto check=msvc::module_actions(descriptor,checked);
    int prerequisites=0,consumers=0;
    for (const auto& action:check.at("actions")) {
        if (action.at("kind")=="compile") { require(action.at("metadata").at("modulePrerequisite")==true); ++prerequisites; }
        else { require(action.at("kind")=="syntax-check" && argument(action,"/Zs") && action.at("outputs").empty()); ++consumers; }
    }
    require(prerequisites==4 && consumers==2);
    Json abi{{"family","msvc"},{"target","x64"},{"toolsetVersion","14.40"},{"sdkVersion","10.0.22621"},{"runtime","MDd"},{"configuration","dev"}};
    Json graph{{"format","cx-msvc-native-project/1"},{"directory",u8(root)},{"entry","app"},{"packages",Json::array({
        {{"id","app"},{"dependencies",Json::array()},{"abi",abi},{"modules",modules},
            {"target",{{"kind","app"},{"directory",u8(root)},{"output","out/app.exe"}}}}})}};
    const auto actual=msvc::native_graph(descriptor,graph);
    require(actual.at("actions").size()==7);
    const auto& link=actual.at("actions").back(); require(link.at("kind")=="link");
    require(actual.at("target").at("objects").size()==6);
    for (const auto& object:actual.at("target").at("objects"))
        require(std::find(link.at("inputs").begin(),link.at("inputs").end(),object)!=link.at("inputs").end());
    auto wrong=modules; wrong["units"][1]["headerUnits"][0]["abi"]["runtime"]="MT";
    rejects([&]{(void)msvc::module_actions(descriptor,wrong);});
    wrong=modules; wrong["standardLibrary"]["standard"]=23;
    rejects([&]{(void)msvc::module_actions(descriptor,wrong);});
    wrong=modules; wrong["units"][0]["name"]="std"; wrong["units"][0]["interface"]=true;
    rejects([&]{(void)msvc::module_actions(descriptor,wrong);});
}
