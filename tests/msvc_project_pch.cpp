// SPDX-License-Identifier: Apache-2.0
#include "msvc_manifest_stages.hpp"
#include <algorithm>
#include <cassert>

using namespace cx;
template<class F> void rejects(F action) {
    bool failed=false; try { action(); } catch(const internal::Failure&) { failed=true; }
    assert(failed);
}
int main() {
    const auto root=fs::absolute(path("explicit-pch-project")).lexically_normal();
    Json tools{{"format","cx-msvc-toolchain/1"},{"family","msvc"},{"target","x64"},
        {"toolsetVersion","14.40"},{"sdkVersion","10.0"},
        {"tools",{{"cl",u8(root/"cl.exe")},{"link",u8(root/"link.exe")}}},
        {"environment",Json::object()}};
    Json abi{{"family","msvc"},{"target","x64"},{"toolsetVersion","14.40"},{"sdkVersion","10.0"},
        {"runtime","MDd"},{"configuration","dev"}};
    const auto unit=[&](string source,string object) {
        return Json{{"source",u8(root/source)},{"sourceName",source},{"object",u8(root/object)},
            {"directory",u8(root)},{"language","c++"},{"standard",20},{"runtime","MDd"},
            {"configuration","dev"},{"debug",true},{"pdb",u8(root/(object+".pdb"))},
            {"includes",Json::array({u8(root/"include")})},{"defines",Strings{"PROFILE=1"}}};
    };
    Json units=Json::array({unit("consumer.cpp","consumer.obj"),unit("creator.cpp","creator.obj")});
    Json settings{{"pch",{{"header","prefix.hpp"},{"creator","creator.cpp"}}}};
    const auto stage=msvc::manifest_stages(root,units,Json::object(),settings,abi,root/"out",20,false,tools);
    assert(stage.at("materializations").empty() && stage.at("pchGroups").size()==1);
    assert(stage.at("units")[0].at("source")==u8(root/"creator.cpp"));
    assert(stage.at("units")[0].at("pchDeclaredSource")==true);
    assert(stage.at("units")[0].at("pch").at("mode")=="create");
    assert(stage.at("units")[1].at("pch").at("mode")=="use");
    assert(stage.at("units")[0].at("pch").at("output")==stage.at("units")[1].at("pch").at("output"));
    Json input{{"descriptor",tools},{"units",stage.at("units")},{"outputDirectory",u8(root/"out")},
        {"target",{{"kind","app"},{"directory",u8(root)},{"output",u8(root/"out/app.exe")},
            {"objects",Strings{u8(root/"creator.obj"),u8(root/"consumer.obj")}},{"abi",abi}}}};
    const auto build=msvc::make_plan(root,input,false);
    const auto& creator=build.at("actions").at(0);
    const auto& consumer=build.at("actions").at(1);
    assert(std::find(creator.at("arguments").begin(),creator.at("arguments").end(),Json("/Ycprefix.hpp"))!=creator.at("arguments").end());
    assert(std::find(consumer.at("arguments").begin(),consumer.at("arguments").end(),Json("/Yuprefix.hpp"))!=consumer.at("arguments").end());
    assert(creator.at("metadata").at("source")==u8(root/"creator.cpp"));
    const auto check=msvc::make_plan(root,input,true);
    assert(check.at("actions").size()==2);
    for(const auto& action:check.at("actions")) {
        assert(action.at("kind")=="syntax-check" && !action.at("metadata").contains("pch"));
    }
    assert(check.at("actions")[0].at("metadata").at("source")==u8(root/"creator.cpp"));
    auto incompatible=units; incompatible[0]["defines"]=Strings{"PROFILE=2"};
    rejects([&] { msvc::manifest_stages(root,incompatible,Json::object(),settings,abi,root/"out",20,false,tools); });
    auto missing=settings; missing["pch"]["creator"]="absent.cpp";
    rejects([&] { msvc::manifest_stages(root,units,Json::object(),missing,abi,root/"out",20,false,tools); });
    rejects([&] { msvc::manifest_stages(root,units,{{"modules",true}},settings,abi,root/"out",20,false,tools); });
    auto released=abi; released["configuration"]="release"; released["runtime"]="MD";
    auto release_units=units;
    for(auto& selected:release_units) { selected["configuration"]="release"; selected["runtime"]="MD"; selected["debug"]=false; selected.erase("pdb"); }
    const auto release=msvc::manifest_stages(root,release_units,Json::object(),settings,released,root/"out",20,false,tools);
    assert(release.at("pchGroups")[0].at("output")!=stage.at("pchGroups")[0].at("output"));
}
