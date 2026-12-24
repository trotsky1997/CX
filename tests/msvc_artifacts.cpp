// SPDX-License-Identifier: Apache-2.0
#include "msvc_artifacts.hpp"
#include <cassert>
using namespace cx;
int main() {
    Temp arena;
    const auto root=fs::absolute(arena.dir).lexically_normal();
    write(root/"front.cpp","extern \"C\" __declspec(dllexport) int front() { return 1; }\n");
    Json tools{{"format","cx-msvc-toolchain/1"},{"family","msvc"},{"host","x64"},{"target","x64"},
        {"toolsetVersion","14.40"},{"sdkVersion","10.0"},{"environment",Json::object()},
        {"tools",{{"cl",u8(root/"cl.exe")},{"link",u8(root/"link.exe")},{"lib",u8(root/"lib.exe")}}},
        {"capabilities",{{"sourceDependencies",false}}},{"includeDirectories",Json::array()},{"libraryDirectories",Json::array()}};
    Json config{{"name","Front"},{"version","1.0"},{"cpp",20},{"safety",{{"mode","legacy"}}},
        {"native",{{"kind","shared"},{"sources",Strings{"front.cpp"}},{"output","Front.dll"},
            {"msvc",{{"exports",Strings{"front"}},{"importLibrary","products/Front.lib"},{"pdb","products/Front.pdb"}}}}}};
    const auto request=msvc::project_input(root,config,Options{},&tools,"front");
    const auto plan=msvc::make_plan(root,request,false);
    Json execution{{"success",true},{"producedOutputs",Json::array()},{"reusedOutputs",Json::array()}};
    for(const auto& action:plan.at("actions"))
        for(const auto& output:action.at("outputs")) execution["producedOutputs"].push_back(output);
    const auto report=msvc::completed_artifact_report(plan,execution);
    assert(report.at("ok")==true && report.at("artifacts").size()==1);
    const auto& artifact=report.at("artifacts")[0];
    assert(artifact.at("package")=="Front" && artifact.at("node")=="front");
    assert(artifact.at("target")=="windows-x64-msvc" && artifact.at("configuration")=="dev");
    assert(artifact.at("importLibrary").at("path")==u8(root/"products/Front.lib"));
    assert(artifact.at("importLibrary").at("abi")==artifact.at("abi"));
    assert(artifact.at("debugArtifacts")[0].at("path")==u8(root/"products/Front.pdb"));
    assert(report.at("graph").at("nodes")[0].at("runtimeDependencies").empty());
    auto reused=execution;
    reused["reusedOutputs"]=execution.at("producedOutputs"); reused["producedOutputs"]=Json::array();
    assert(msvc::completed_artifact_report(plan,reused).at("artifacts")[0].at("importLibrary").at("state")=="reused");
    auto partial=execution; partial["success"]=false;
    assert(msvc::completed_artifact_report(plan,partial).at("ok")==false);
    auto unobserved=execution;
    unobserved["producedOutputs"]=Json::array({plan.at("target").at("output")});
    const auto primary=msvc::completed_artifact_report(plan,unobserved);
    assert(primary.at("ok")==true && !primary.at("artifacts")[0].contains("importLibrary"));
    assert(!primary.at("artifacts")[0].contains("debugArtifacts"));
    const auto check=msvc::make_plan(root,request,true);
    assert(msvc::completed_artifact_report(check,execution).at("ok")==false);
    auto module_plan=plan;
    auto& compile=module_plan["actions"][0];
    const auto ifc=u8(root/"products/Front.ifc");
    compile["metadata"]["moduleDelivery"]={{"name","front"},{"ifc",ifc},{"imports",Json::array()},{"kind","named"}};
    compile["outputs"].push_back(ifc);
    auto module_execution=execution; module_execution["producedOutputs"].push_back(ifc);
    const auto module_report=msvc::completed_artifact_report(module_plan,module_execution);
    assert(module_report.at("ok")==true && module_report.at("modules").size()==1);
    assert(module_report.at("modules")[0].at("module_name")=="front");
    assert(module_report.at("modules")[0].at("identity").at("toolset")=="14.40");
    assert(module_report.at("modules")[0].at("abi")==compile.at("metadata").at("abi"));
    assert(msvc::completed_artifact_report(module_plan,execution).at("modules").empty());
}
