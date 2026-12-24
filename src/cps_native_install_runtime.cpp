// SPDX-License-Identifier: Apache-2.0
#include "cps_native_install_runtime.hpp"
#include "cps_multi_configuration_artifacts.hpp"
#include "cps_external_runtime_inputs.hpp"
#include <algorithm>
#include <map>
#include <set>

namespace cx::cps {
namespace {
Error error(string message) { return {"cps-native-runtime",std::move(message),{}}; }
const Json& observed(const Json& input) { return input.contains("artifactReport")?input.at("artifactReport"):input; }
bool same_path(const Path& a,const Path& b,bool windows) {
    auto left=u8(a.lexically_normal()),right=u8(b.lexically_normal());
    if(windows) {
        const auto fold=[](char c) { return c>='A' && c<='Z'?static_cast<char>(c+('a'-'A')):c; };
        std::transform(left.begin(),left.end(),left.begin(),fold);
        std::transform(right.begin(),right.end(),right.begin(),fold);
    }
    return left==right;
}
Result<std::vector<Package>> packages_from_exports(const std::vector<PackageLayoutExport>& exports) {
    std::vector<Package> packages;
    for(const auto& output:exports) {
        const auto descriptor=path(output.install_manifest.at("descriptor").get<string>());
        const PackageLayoutDocument* primary=nullptr;
        std::vector<std::pair<Path,Json>> appendices;
        for(const auto& document:output.documents) {
            if(document.destination==descriptor) primary=&document;
            else if(document.document.contains("components")) appendices.emplace_back(output.prefix/document.destination,document.document);
        }
        if(!primary) return std::unexpected(error("Export has no primary CPS document: "+output.package));
        auto merged=merge_documents(primary->document,appendices);
        if(!merged) return std::unexpected(merged.error());
        auto package=parse_package(*merged,output.prefix/descriptor);
        if(!package) return std::unexpected(package.error());
        packages.push_back(std::move(*package));
    }
    return packages;
}
struct Binding {
    const PackageArtifactBinding* mapping;
    const NativePackageLayout* package;
    const Json* artifact;
    string component;
};
}
Result<std::vector<InstalledRuntimeStage>> native_install_runtime_plans(
    const std::vector<NativePackageLayout>& layouts,const std::vector<PackageLayoutExport>& exports,
    const Json& input) {
    bool requested=false;
    for(const auto& layout:layouts) requested=requested || !layout.runtime_stages.empty();
    if(!requested) return std::vector<InstalledRuntimeStage>{};
    try {
        if(input.value("format",string{})=="cx-build-artifact-reports/1") {
            const auto reports=native_artifact_reports(input);
            std::set<std::pair<string,string>> selections;
            for(const auto& layout:layouts) for(const auto& stage:layout.runtime_stages)
                for(const auto& configuration:layout.configurations) if(configuration.configuration==stage.configuration)
                    selections.emplace(native_report_target(layout,reports),configuration.source_configuration);
            std::vector<InstalledRuntimeStage> result;
            for(const auto& [target,configuration]:selections) {
                std::vector<NativePackageLayout> selected;
                for(const auto& layout:layouts) {
                    if(!layout.configurations.empty() && native_report_target(layout,reports)!=target) continue;
                    auto copy=layout;
                    copy.configurations.erase(std::remove_if(copy.configurations.begin(),copy.configurations.end(),
                        [&](const PackageConfigurationLayout& item) { return item.source_configuration!=configuration; }),copy.configurations.end());
                    copy.runtime_stages.erase(std::remove_if(copy.runtime_stages.begin(),copy.runtime_stages.end(),
                        [&](const PackageRuntimeStage& item) {
                            return std::none_of(copy.configurations.begin(),copy.configurations.end(),
                                [&](const PackageConfigurationLayout& value) { return value.configuration==item.configuration; });
                        }),copy.runtime_stages.end());
                    selected.push_back(std::move(copy));
                }
                auto stages=native_install_runtime_plans(selected,exports,select_native_artifacts(reports,{target,configuration}));
                if(!stages) return std::unexpected(stages.error());
                result.insert(result.end(),std::make_move_iterator(stages->begin()),std::make_move_iterator(stages->end()));
            }
            std::map<Path,Path> destinations;
            for(const auto& stage:result) for(const auto& file:stage.plan.files) {
                const auto [found,inserted]=destinations.emplace(file.destination.lexically_normal(),file.source.lexically_normal());
                if(!inserted && found->second!=file.source.lexically_normal())
                    return std::unexpected(error("Different runtime configurations share an installation destination"));
            }
            return result;
        }
        const auto& report=observed(input);
        if(!report.contains("graph") || !report.at("graph").contains("nodes") ||
           !report.at("graph").at("nodes").is_array())
            return std::unexpected(error("Runtime stages require the observed native project's graph"));
        auto packages=packages_from_exports(exports);
        if(!packages) return std::unexpected(packages.error());
        auto external=external_runtime_inputs(layouts,report.at("configuration").get<string>(),report.at("target").get<string>());
        if(!external) return std::unexpected(external.error());
        for(const auto& input:*external) {
            const auto found=std::find_if(packages->begin(),packages->end(),[&](const Package& package) { return package.name==input.package.name; });
            if(found==packages->end()) packages->push_back(input.package);
            else if(found->descriptor.lexically_normal()!=input.package.descriptor.lexically_normal())
                return std::unexpected(error("External and exported package names select different installed descriptors: "+input.package.name));
        }
        std::map<string,const Json*> graph_nodes;
        for(const auto& node:report.at("graph").at("nodes")) {
            const auto id=node.at("id").get<string>();
            if(!graph_nodes.emplace(id,&node).second) return std::unexpected(error("Native graph node is repeated: "+id));
        }
        std::vector<InstalledRuntimeStage> stages;
        std::set<string> destinations;
        for(const auto& layout:layouts) for(const auto& request:layout.runtime_stages) {
            const PackageConfigurationLayout* configuration=nullptr;
            for(const auto& item:layout.configurations) if(item.configuration==request.configuration) {
                if(configuration) return std::unexpected(error("Runtime configuration is ambiguous"));
                configuration=&item;
            }
            if(!configuration) return std::unexpected(error("Runtime stage selects an unexported configuration: "+request.configuration));
            const auto source_configuration=configuration->source_configuration;
            if(report.value("configuration",string{})!=source_configuration)
                return std::unexpected(error("Runtime stage needs the actual report for source configuration "+source_configuration));
            const auto target=report.at("target").get<string>();
            std::map<string,const Json*> records;
            for(const auto& artifact:report.at("artifacts")) {
                if(artifact.value("configuration",string{})!=source_configuration) continue;
                const auto id=artifact.at("node").get<string>();
                if(!records.emplace(id,&artifact).second) return std::unexpected(error("Observed native node is ambiguous: "+id));
            }
            std::map<string,Binding> bindings;
            for(const auto& candidate:layouts) for(const auto& selected:candidate.configurations) {
                if(selected.source_configuration!=source_configuration || selected.configuration!=request.configuration) continue;
                for(const auto& binding:selected.artifacts) {
                    const auto record=records.find(binding.node);
                    if(record==records.end()) return std::unexpected(error("Installed runtime binding lacks an observed product: "+binding.node));
                    if(!bindings.emplace(binding.node,Binding{&binding,&candidate,record->second,record->second->at("component").get<string>()}).second)
                        return std::unexpected(error("Native node has multiple installed runtime mappings: "+binding.node));
                }
            }
            const auto root=bindings.find(request.node);
            if(root==bindings.end() || root->second.package->package!=layout.package)
                return std::unexpected(error("Runtime root is not a bound product of its package: "+request.node));
            if(request.destination.empty() || request.destination.is_absolute() || request.destination.has_root_path())
                return std::unexpected(error("Runtime destination must be prefix-relative"));
            for(const auto& part:request.destination) if(part==".." || part==".")
                return std::unexpected(error("Runtime destination cannot traverse the installation prefix"));
            const auto directory=(layout.prefix/request.destination).lexically_normal();
            const auto identity=u8(directory)+":"+request.configuration;
            if(!destinations.insert(identity).second)
                return std::unexpected(error("Runtime stage destination/configuration is repeated"));
            const auto selected_target=machine(target);
            ResolveOptions resolver;
            resolver.preferences={request.configuration};
            resolver.target={{"id",target},{"isa",selected_target.arch},
                {"kernel",selected_target.os=="macos"?"darwin":selected_target.os}};
            if(selected_target.os=="windows") {
                resolver.target["c_runtime"]=selected_target.abi=="msvc"?"msvcrt":"mingw";
                resolver.target["cpp_runtime"]=selected_target.abi=="msvc"?"msvc":"libstdc++";
            }
            const auto root_reference=layout.package+":"+root->second.component+"@"+request.configuration;
            auto resolution=resolve(*packages,{root_reference},resolver);
            if(!resolution) return std::unexpected(resolution.error());
            RuntimePlanOptions options{directory,source_configuration,resolver.target,selected_target.os=="windows"};
            auto candidate=runtime_plan(resolution->usage,options);
            if(!candidate) return std::unexpected(candidate.error());
            NativeComponentRuntimeGraph graph;
            graph.configuration=source_configuration; graph.target=target; graph.roots={request.node};
            std::set<string> visited;
            std::set<string> runtime_reachable;
            Strings pending{request.node};
            while(!pending.empty()) {
                const auto id=pending.back(); pending.pop_back();
                if(!visited.insert(id).second) continue;
                const auto record=graph_nodes.find(id);
                if(record==graph_nodes.end()) return std::unexpected(error("Native dependency has no observed graph node: "+id));
                const auto& declared=*record->second;
                const auto kind=declared.at("kind").get<string>();
                NativeComponentRuntimeNode node; node.id=id;
                if(declared.value("role",string("target"))=="host") node.role=NativeComponentRole::tool;
                else if(kind=="interface") node.role=NativeComponentRole::interface_;
                else if(kind=="static") node.role=NativeComponentRole::static_;
                else if(kind=="shared") node.role=NativeComponentRole::shared;
                else if(kind=="tool") node.role=NativeComponentRole::tool;
                else if(kind=="app" || kind=="executable" || kind=="test") node.role=NativeComponentRole::executable_;
                else if(kind=="installed") {
                    if(std::none_of(external->begin(),external->end(),[&](const ExternalRuntimeInput& input) { return input.node==id; }))
                        return std::unexpected(error("Installed graph node requires an explicit externalRuntime relationship: "+id));
                    node.role=NativeComponentRole::interface_;
                }
                else return std::unexpected(error("Native dependency has no representable installed product relation: "+id+" ("+kind+")"));
                if(!declared.contains("runtimeDependencies") || !declared.at("runtimeDependencies").is_array())
                    return std::unexpected(error("Native graph has no explicit runtime dependency edges: "+id));
                node.dependencies=declared.at("runtimeDependencies").get<Strings>();
                if(node.role!=NativeComponentRole::tool || id==request.node) {
                    runtime_reachable.insert(id);
                    pending.insert(pending.end(),node.dependencies.begin(),node.dependencies.end());
                    if(node.role!=NativeComponentRole::interface_) {
                        const auto bound=bindings.find(id);
                        if(bound==bindings.end()) return std::unexpected(error("Reachable native product has no explicit installation mapping: "+id));
                        node.installed_runtime=bound->second.package->prefix/bound->second.mapping->destination;
                        if(!bound->second.mapping->link_destination.empty())
                            node.installed_link=bound->second.package->prefix/bound->second.mapping->link_destination;
                    }
                }
                graph.nodes.push_back(std::move(node));
            }
            auto selected=native_component_runtime_plan(graph,report,*candidate,options);
            if(!selected) return std::unexpected(error(selected.error));
            auto installed=external_runtime_files(*external,runtime_reachable,*resolution,options);
            if(!installed) return std::unexpected(installed.error());
            for(const auto& file:installed->files) {
                const auto found=std::find_if(selected.plan->files.begin(),selected.plan->files.end(),[&](const RuntimeFile& other) {
                    return same_path(other.destination,file.destination,options.windows);
                });
                if(found!=selected.plan->files.end()) {
                    if(!same_path(found->source,file.source,options.windows))
                        return std::unexpected(error("Native and external runtime files collide"));
                } else selected.plan->files.push_back(file);
            }
            for(const auto& directory:installed->search_directories)
                if(std::find(selected.plan->search_directories.begin(),selected.plan->search_directories.end(),directory)==selected.plan->search_directories.end())
                    selected.plan->search_directories.push_back(directory);
            for(const auto& file:candidate->files) {
                const bool represented=std::any_of(selected.plan->files.begin(),selected.plan->files.end(),
                    [&](const RuntimeFile& bound) { return same_path(bound.source,file.source,options.windows); });
                if(!represented) return std::unexpected(error("Resolved CPS runtime file has no observed native graph relation: "+u8(file.source)));
            }
            stages.push_back({request.node,request.configuration,source_configuration,*selected.plan,
                layout.package,root->second.component,layout.prefix,target});
        }
        // Runtime copies may not replace another installed product, descriptor
        // or manifest, including when the caller selected --force.
        for(const auto& stage:stages) {
            const bool windows=machine(report.at("target").get<string>()).os=="windows";
            for(const auto& file:stage.plan.files) {
                if(same_path(file.source,file.destination,windows)) continue;
                for(const auto& package:exports) {
                    for(const auto& product:package.install_manifest.at("files"))
                        if(same_path(package.prefix/path(product.at("destination").get<string>()),file.destination,windows))
                            return std::unexpected(error("Runtime destination collides with an installed product: "+u8(file.destination)));
                    for(const auto& document:package.documents)
                        if(same_path(package.prefix/document.destination,file.destination,windows))
                            return std::unexpected(error("Runtime destination collides with an installed CPS document"));
                    auto manifest=path(package.install_manifest.at("descriptor").get<string>());
                    manifest.replace_extension(".install.json");
                    if(same_path(package.prefix/manifest,file.destination,windows))
                        return std::unexpected(error("Runtime destination collides with an installation manifest"));
                }
            }
        }
        return stages;
    } catch(const std::exception& failure) { return std::unexpected(error(failure.what())); }
}
Result<Json> install_observed_native_packages(const std::vector<NativePackageLayout>& layouts,
                                              const Json& artifacts,bool replace) {
    std::vector<PackageLayoutExport> exports;
    try { exports=export_native_report_batch(layouts,artifacts); }
    catch(const std::exception& failure) { return std::unexpected(error(failure.what())); }
    auto stages=native_install_runtime_plans(layouts,exports,artifacts);
    if(!stages) return std::unexpected(stages.error());
    auto delivered=install_native_package_layouts(exports,replace);
    if(!delivered || !delivered->value("ok",false)) return delivered;
    (*delivered)["runtimeStages"]=Json::array();
    std::map<string,Json> manifests;
    for(const auto& package:exports) manifests.emplace(package.package,package.install_manifest);
    for(const auto& stage:*stages) {
        auto plan=stage.plan;
        Json already=Json::array();
        const auto target=machine(stage.target);
        plan.files.erase(std::remove_if(plan.files.begin(),plan.files.end(),[&](const RuntimeFile& file) {
            if(!same_path(file.source,file.destination,target.os=="windows")) return false;
            already.push_back(u8(file.destination)); return true;
        }),plan.files.end());
        RuntimeStageOptions options;
        options.replace=replace;
        options.destination_directory=stage.plan.files.empty()?Path{}:stage.plan.files.front().destination.parent_path();
        Json result{{"ok",true},{"copiedFiles",0},{"files",Json::array()},{"executed",false}};
        if(!plan.files.empty()) {
            auto copied=stage_runtime(plan,options);
            if(copied) result=std::move(*copied);
            else result={{"ok",false},{"error",{{"code",copied.error().code},{"message",copied.error().message}}}};
        }
        result["node"]=stage.node; result["configuration"]=stage.configuration;
        result["sourceConfiguration"]=stage.source_configuration;
        result["providedByInstallation"]=already;
        auto& manifest=manifests.at(stage.package);
        if(!manifest.contains("runtimeReferences")) manifest["runtimeReferences"]=Json::array();
        for(const auto& provided:already)
            manifest["runtimeReferences"].push_back({{"destination",u8(path(provided.get<string>()).lexically_relative(stage.prefix))},
                {"configuration",stage.configuration},{"node",stage.node}});
        for(const auto& file:result.value("files",Json::array())) if(file.value("status",string{})=="copied")
            manifest["files"].push_back({{"source",file.at("source")},{"destination",u8(path(file.at("destination").get<string>()).lexically_relative(stage.prefix))},
                {"kind","runtime"},{"component",stage.component},{"configuration",stage.configuration},
                {"sourceConfiguration",stage.source_configuration}});
        const PackageLayoutExport* owner=nullptr;
        for(const auto& package:exports) if(package.package==stage.package) owner=&package;
        if(!owner) return std::unexpected(error("Runtime installation manifest owner disappeared"));
        auto recorded=update_native_install_manifest(*owner,manifest);
        if(!recorded) {
            result["ok"]=false;
            result["manifestError"]={{"code",recorded.error().code},{"message",recorded.error().message}};
        }
        (*delivered)["runtimeStages"].push_back(std::move(result));
        if(!delivered->at("runtimeStages").back().value("ok",false)) {
            (*delivered)["ok"]=false; (*delivered)["partial"]=true; return delivered;
        }
    }
    return delivered;
}
}
