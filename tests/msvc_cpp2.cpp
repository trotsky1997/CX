// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_backend.hpp"
#include "../src/msvc_cpp2.hpp"
#include "../src/backend_extensions.hpp"
#include <algorithm>
#include <cstdlib>
using namespace cx;
namespace {
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
template<class F> void rejects(const string& code,F operation) {
    bool failed=false;
    try { operation(); } catch (const internal::Failure& error) { failed=error.code==code; }
    require(failed);
}
bool contains(const Json& array,const string& value) { return std::find(array.begin(),array.end(),Json(value))!=array.end(); }
}
int main() {
    const auto root=fs::absolute(path("msvc-cpp2-stage-fixture")).lexically_normal();
    Json descriptor{{"format","cx-msvc-toolchain/1"},{"family","msvc"},{"target","x64"},{"host","x64"},
        {"toolsetVersion","14.50"},{"sdkVersion","10.0.26100"},
        {"capabilities",{{"sourceDependencies",true},{"cxx23Preview",true}}},
        {"tools",{{"cl","C:/selected-vs/cl.exe"},{"link","C:/selected-vs/link.exe"},{"lib","C:/selected-vs/lib.exe"}}}};
    Json cfg{{"name","cpp2-app"},{"cpp",20},{"safety",{{"mode","strict"}}},
        {"toolchain",{{"compiler","msvc"}}},
        {"cppfront",{{"mode","mixed"}}},
        {"native",{{"kind","app"},{"sources",Json::array({"src/main.cpp2"})},
            {"common",{{"includes",Json::array({"include"})},{"defines",Json::array({"VALUE=42"})}}}}}};
    Options options;
    const auto input=msvc::project_input(root,cfg,options,&descriptor);
    require(msvc::has_cpp2_stages(input));
    const auto plan=msvc::make_plan(root,input);
    require(plan.at("deferredCpp2")==true && plan.at("execution")=="not-started" && plan.at("actions").empty());
    require(plan.at("planning")=="awaiting-cpp2-strict-preconditions");
    const auto& stage=plan.at("cpp2Stages")[0];
    require(stage.at("strict").at("required")==true && stage.at("strict").at("msvcTargetProof")==false);
    require(stage.at("strict").at("execution")=="not-started" && stage.at("generatedOutputs")=="pending-translation");
    require(plan.at("phases")[0].at("kind")=="builtin-cpp2-translation");
    require(plan.at("phases")[1].at("kind")=="cxc-strict-precondition");
    require(plan.at("phases")[2].at("kind")=="compiler-actions");
    require(msvc::make_plan(root,input,true).at("mode")=="syntax-only");
    rejects("msvc_compdb_deferred",[&]{(void)msvc::compilation_database(plan);});
    const auto unit=input.at("units")[0];
    const auto frontend=msvc::cpp2_frontend_arguments(unit);
    require(std::find(frontend.begin(),frontend.end(),"-DVALUE=42")!=frontend.end());
    require(std::find(frontend.begin(),frontend.end(),u8(root/"include"))!=frontend.end());
    rejects("msvc_cpp2",[&]{(void)msvc::compile_action(descriptor,unit);});
    {
        auto bad=cfg; bad["safety"]["mode"]="legacy";
        rejects("msvc_cpp2_safety",[&]{(void)msvc::project_input(root,bad,options,&descriptor);});
        bad["safety"]["mode"]="verified";
        rejects("msvc_cpp2_safety",[&]{(void)msvc::project_input(root,bad,options,&descriptor);});
        auto override_mode=options; override_mode.safety_mode="legacy";
        rejects("msvc_cpp2_safety",[&]{(void)msvc::project_input(root,cfg,override_mode,&descriptor);});
        bad=cfg; bad["cpp"]=29;
        rejects("msvc_cpp2_language",[&]{(void)msvc::project_input(root,bad,options,&descriptor);});
        bad=cfg; bad["native"]["modules"]=true;
        rejects("msvc_cpp2_combination",[&]{(void)msvc::project_input(root,bad,options,&descriptor);});
        bad=cfg; bad["native"]["precompile"]={{"headers",Json::array({"prefix.hpp"})}};
        rejects("msvc_cpp2_combination",[&]{(void)msvc::project_input(root,bad,options,&descriptor);});
        bad=cfg; bad["native"]["sources"].push_back("src/legacy.cpp");
        rejects("msvc_cpp2_combination",[&]{(void)msvc::project_input(root,bad,options,&descriptor);});
        bad=unit; bad["options"]=Json::array({"/clr"});
        rejects("msvc_cpp2_arguments",[&]{(void)msvc::cpp2_frontend_arguments(bad);});
        bad=unit; bad["forceIncludes"]=Json::array({"prefix.hpp"});
        rejects("msvc_cpp2_combination",[&]{(void)msvc::cpp2_frontend_arguments(bad);});
        bad=input; bad["descriptor"]["target"]="arm64";
        rejects("msvc_cpp2_target",[&]{(void)msvc::make_plan(root,bad);});
    }
    {
        auto preview=cfg; preview["cpp"]=23; auto unavailable=descriptor;
        unavailable["capabilities"]["cxx23Preview"]=false;
        const auto pending=msvc::project_input(root,preview,options,&unavailable);
        rejects("msvc_cpp2_language",[&]{(void)msvc::make_plan(root,pending);});
    }
    // Composition fixture only: constructing this object is not Strict evidence.
    Cpp2Translation translation;
    translation.source=root/"src/main.cpp2"; translation.generated=root/"generated/main.cpp";
    translation.include=root/"sdk/cpp2";
    Cpp2SourceMap source_map; source_map.source=translation.source; source_map.lines={{10,3},{20,7}};
    translation.locations[translation.generated]=source_map;
    translation.data={{"inputs",Json::array({{{"sourceMap",u8(root/"generated/main.cpp.cxmap")}}})}};
    const auto strict=msvc::cpp2_strict_arguments(unit,translation);
    require(std::find(strict.begin(),strict.end(),"-fcx-safety=strict")!=strict.end());
    require(std::find(strict.begin(),strict.end(),"-fsyntax-only")!=strict.end());
    require(std::find(strict.begin(),strict.end(),"-isystem")!=strict.end());
    require(strict.back()==u8(translation.generated));
    const auto generated=msvc::cpp2_generated_unit(unit,translation);
    require(!generated.contains("cpp2Frontend") && generated.at("source")==u8(translation.generated));
    require(contains(generated.at("includes"),u8(translation.include)) && contains(generated.at("options"),"/Zc:__cplusplus"));
    const auto action=msvc::compile_action(descriptor,generated);
    require(action.at("metadata").at("source")==u8(translation.generated));
    require(contains(action.at("inputs"),u8(translation.source)));
    require(contains(action.at("inputs"),u8(root/"generated/main.cpp.cxmap")));
    auto materialized=input; materialized["units"]=Json::array({generated});
    const auto actual=msvc::make_plan(root,materialized);
    require(!actual.value("deferredCpp2",false) && actual.at("actions")[0].at("kind")=="compile");
    const auto commands=msvc::compilation_database(actual).at("commands");
    require(commands[0].at("file")==u8(translation.generated));
    require(commands[0].at("cx").at("source")==u8(translation.source));
    const auto checked=msvc::make_plan(root,materialized,true);
    require(checked.at("actions").size()==1 && checked.at("actions")[0].at("kind")=="syntax-check");
    require(checked.at("actions")[0].at("outputs").empty());
    {
        auto stored=std::make_shared<Cpp2Translation>(translation);
        msvc::Cpp2Translations maps{stored};
        auto diagnostics=msvc::diagnostics(u8(translation.generated)+"(10,9): error C2065: undeclared\n"+
            u8(translation.generated)+"(11,5): note: generated helper\n",root);
        msvc::map_cpp2_diagnostics(diagnostics,maps,root);
        const auto& mapped=diagnostics.at("records")[0];
        require(mapped.at("path")==u8(translation.source) && mapped.at("line")==3 && mapped.at("column")==1);
        require(mapped.at("locationPrecision")=="line" && mapped.at("generatedLocation").at("column")=="9");
        require(diagnostics.at("records")[1].at("path")==u8(translation.generated));
        require(!diagnostics.at("records")[1].contains("generatedLocation"));
        Json cxc=Json::array({{{"source",u8(translation.generated)},{"line",20},{"column",6},{"excerpt","generated"},
            {"fixits",Json::array({{{"replacement","bad generated edit"}}})}}});
        msvc::map_cpp2_diagnostics(cxc,maps,root);
        require(cxc[0].at("source")==u8(translation.source) && cxc[0].at("line")==7);
        require(!cxc[0].contains("excerpt") && !cxc[0].contains("fixits"));
    }
    {
        auto graph=input; graph.erase("units");
        auto base=generated; base.erase("cpp2Translation"); base["source"]=u8(root/"legacy/base.cpp");
        base["object"]=u8(root/"base/base.obj");
        Json library{{"kind","static"},{"directory",u8(root)},{"output",u8(root/"base/base.lib")},
            {"abi",input.at("abi")}};
        graph["graph"]={{"format","cx-msvc-native-project/1"},{"directory",u8(root)},{"entry","app"},
            {"packages",Json::array({{{"id","app"},{"dependencies",Json::array({"base"})},
                {"units",Json::array({unit})},{"target",input.at("target")},{"abi",input.at("abi")}},
                {{"id","base"},{"dependencies",Json::array()},{"units",Json::array({base})},
                    {"target",library},{"abi",input.at("abi")}}})}};
        require(msvc::make_plan(root,graph).at("cpp2Stages").size()==1);
        graph["graph"]["packages"][0]["units"]=Json::array({generated});
        const auto closure=msvc::make_plan(root,graph);
        require(closure.at("actions")[0].at("metadata").at("package")=="base");
        require(closure.at("actions")[1].at("kind")=="archive");
        require(closure.at("actions").back().at("kind")=="link");
        require(contains(closure.at("actions").back().at("inputs"),u8(root/"base/base.lib")));
    }
}
