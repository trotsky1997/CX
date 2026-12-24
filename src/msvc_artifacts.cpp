// SPDX-License-Identifier: Apache-2.0
#include "msvc_artifacts.hpp"
#include <algorithm>
#include <optional>
#include <set>

namespace cx::msvc {
Json completed_artifact_report(const Json& plan,const Json& execution) {
    Json report{{"format","cx-build-artifacts/1"},{"command","build"},{"status","unavailable"},
        {"ok",false},{"artifacts",Json::array()},{"modules",Json::array()},{"errors",Json::array()}};
    try {
    if(plan.value("mode",string{})!="build" || !execution.value("success",false)) {
        report["errors"].push_back("Only a completed successful build supplies installed products"); return report;
    }
    std::map<string,string> states;
    for(const auto& output:execution.value("producedOutputs",Json::array())) states[output.get<string>()]="produced";
    for(const auto& output:execution.value("reusedOutputs",Json::array())) states.try_emplace(output.get<string>(),"reused");
    Json targets=Json::object();
    if(plan.contains("graph")) {
        for(const auto& [id,entry]:plan.at("graph").at("artifacts").items()) targets[id]=entry.at("target");
        if(plan.at("graph").contains("runtimeGraph")) report["graph"]=plan.at("graph").at("runtimeGraph");
    } else if(plan.contains("target")) {
        const auto& target=plan.at("target");
        const auto meta=target.value("packageMetadata",Json::object());
        const auto id=meta.value("node",string{});
        if(!id.empty()) {
            targets[id]=target;
            report["graph"]={{"nodes",Json::array({{{"id",id},{"kind",target.at("kind")},{"role","target"},
                {"dependencies",Json::array()},{"runtimeDependencies",Json::array()},{"packageMetadata",meta}}})},
                {"roots",Strings{id}},{"edgeModel","single-msvc-target"}};
        }
    }
    if(targets.empty()) report["errors"].push_back("No native project package metadata was supplied");
    std::optional<string> configuration,target_identity;
    for(const auto& [id,target]:targets.items()) {
        const auto meta=target.value("packageMetadata",Json::object());
        const auto output=target.at("output").get<string>();
        const auto abi=target.value("abi",plan.value("identity",Json::object()));
        const auto package=meta.value("package",string{}),version=meta.value("version",string{});
        const auto selected=meta.value("target",string{});
        const auto mode=abi.value("configuration",string{});
        if(package.empty() || version.empty() || selected.empty() || mode.empty() || !states.contains(output)) {
            report["errors"].push_back({{"node",id},{"message","Package identity, configuration or observed primary output is unavailable"}});
            continue;
        }
        if((configuration && *configuration!=mode) || (target_identity && *target_identity!=selected)) {
            report["errors"].push_back({{"node",id},{"message","A report cannot combine different target/configuration identities"}});
            continue;
        }
        configuration=mode; target_identity=selected;
        Json artifact{{"node",id},{"component",meta.value("component",package)},{"package",package},{"version",version},
            {"cpp",meta.value("cpp",23)},{"kind",target.at("kind")},{"path",output},{"state",states.at(output)},
            {"configuration",mode},{"role","target"},{"target",selected},{"abi",abi},
            {"sourceDirectory",meta.value("sourceDirectory",target.value("directory",string{}))},
            {"sourceKind",meta.value("sourceKind",string("workspace"))},
            {"linkStatus",states.at(output)=="produced"?"linked":"reused"}};
        for(const auto& action:plan.at("actions")) {
            const auto outputs=action.value("outputs",Strings{});
            if(std::find(outputs.begin(),outputs.end(),output)==outputs.end()) continue;
            const auto data=action.value("metadata",Json::object());
            if(data.contains("importLibraryDeclaration")) {
                const auto& declared=data.at("importLibraryDeclaration");
                if(declared.contains("importLibrary")) {
                    const auto file=declared.at("importLibrary").get<string>();
                    if(states.contains(file))
                        artifact["importLibrary"]={{"path",file},{"state",states.at(file)},{"role","import-library"},{"abi",abi}};
                }
            }
        }
        if(target.contains("pdb")) {
            const auto file=target.at("pdb").get<string>();
            if(states.contains(file))
                artifact["debugArtifacts"]=Json::array({{{"kind","program-pdb"},{"path",file},{"state",states.at(file)}}});
        }
        report["artifacts"].push_back(std::move(artifact));
        for(const auto& action:plan.at("actions")) {
            const auto metadata=action.value("metadata",Json::object());
            if(!metadata.contains("moduleDelivery") ||
               (metadata.contains("package") && metadata.at("package")!=id)) continue;
            // A standalone project has one owning target. Graph compiler
            // actions carry their actual package ID in metadata.package.
            if(!metadata.contains("package") && targets.size()!=1) continue;
            const auto& module=metadata.at("moduleDelivery");
            const auto file=module.at("ifc").get<string>();
            const auto declared_outputs=action.value("outputs",Strings{});
            if(!states.contains(file) || std::find(declared_outputs.begin(),declared_outputs.end(),file)==declared_outputs.end()) continue;
            const auto producer=metadata.value("abi",abi);
            if(!producer.contains("toolsetVersion") || !producer.contains("runtime") || !producer.contains("standard")) {
                report["errors"].push_back({{"node",id},{"message","Produced IFC lacks its actual toolset/CRT/language identity"}});
                continue;
            }
            const auto standard=producer.at("standard").is_string()?producer.at("standard").get<string>():producer.at("standard").dump();
            Json identity{{"compiler","msvc"},{"compiler_version",producer.at("toolsetVersion")},
                {"target",selected},{"abi","msvc"},{"cpp_standard",standard},{"stdlib","msvc"},{"bmi_format","ifc"},
                {"toolset",producer.at("toolsetVersion")},{"crt",producer.at("runtime")}};
            report["modules"].push_back({{"node",id},{"package",package},{"version",version},
                {"module_name",module.at("name")},{"kind","prebuilt_bmi"},{"role","prebuilt_bmi"},
                {"path",file},{"state",states.at(file)},{"configuration",mode},{"target",selected},{"present",true},
                {"identity",std::move(identity)},{"abi",producer},{"imports",module.at("imports")}});
        }
    }
    if(configuration) report["configuration"]=*configuration;
    if(target_identity) report["target"]=*target_identity;
    report["workspace"]=plan.at("root");
    if(report.at("errors").empty()) { report["ok"]=true; report["status"]="produced"; }
    } catch(const std::exception& error) {
        report["ok"]=false; report["status"]="unavailable"; report["errors"].push_back(error.what());
    }
    return report;
}
}
