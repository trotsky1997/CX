// SPDX-License-Identifier: Apache-2.0
#include "cps_layout_host_tools.hpp"
#include "cps_native_tool_exports.hpp"
#include "cps_appendix_export.hpp"
#include <algorithm>
#include <set>
namespace cx::cps {
namespace {
string text(const Json& value,const char* key) {
    if(!value.contains(key) || !value.at(key).is_string() || value.at(key).get_ref<const string&>().empty())
        throw std::invalid_argument(string("hostTools requires nonempty ")+key);
    const auto result=value.at(key).get<string>();
    if(result.find('\0')!=string::npos || result.find_first_of("\r\n")!=string::npos)
        throw std::invalid_argument("Host tool coordinate contains a control character");
    return result;
}
void append(Json& array,const Json& value) {
    if(array.is_null()) array=Json::array();
    if(!array.is_array()) throw std::invalid_argument("Host tool usage requires a component reference array");
    if(std::find(array.begin(),array.end(),value)==array.end()) array.push_back(value);
}
void component_name(const string& name) {
    if(name.empty() || name.find_first_of(":@/\\\r\n")!=string::npos || name.find('\0')!=string::npos)
        throw std::invalid_argument("Host tool component/configuration must have an ordinary name");
}
struct Observation { Json report,artifact; };
Observation select(const std::vector<Json>& reports,const Json& spec,const string& node,const string& kind) {
    const auto source=text(spec,"sourceConfiguration"),target=text(spec,"hostTarget");
    const auto report_target=spec.value("reportTarget",string{});
    std::optional<Observation> selected;
    for(const auto& report:reports) {
        if(!report_target.empty() && report.value("target",string{})!=report_target) continue;
        if(report.value("format",string{})!="cx-build-artifacts/1" || report.value("command",string{})!="build" ||
           report.value("status",string{})!="produced" || report.value("ok",false)!=true ||
           !report.contains("artifacts") || !report.at("artifacts").is_array()) continue;
        for(const auto& artifact:report.at("artifacts")) {
            if(artifact.value("node",string{})!=node || artifact.value("configuration",string{})!=source ||
               artifact.value("target",string{})!=target) continue;
            if(artifact.value("role",string{})!="host" ||
               (kind=="tool" && artifact.value("kind",string{})!="tool" && artifact.value("kind",string{})!="app" &&
                artifact.value("kind",string{})!="executable") ||
               (kind=="host-runtime" && artifact.value("kind",string{})!="shared"))
                throw std::invalid_argument("Selected host artifact has an incompatible role/kind: "+node);
            const auto file=path(text(artifact,"path"));
            const auto state=artifact.value("state",artifact.value("linkStatus",string{}));
            if(!file.is_absolute() || (state!="produced" && state!="reused" && state!="linked" && state!="cached" && state!="success"))
                throw std::invalid_argument("Host artifact requires an absolute observed output and a successful output state");
            text(artifact,"package"); text(artifact,"version");
            if(spec.contains("observedPackage") && text(spec,"observedPackage")!=text(artifact,"package"))
                throw std::invalid_argument("Host tool package differs from its observed package");
            if(spec.contains("observedVersion") && text(spec,"observedVersion")!=text(artifact,"version"))
                throw std::invalid_argument("Host tool version differs from its observed version");
            if(selected) {
                auto prior=selected->artifact,current=artifact;
                for(const char* key:{"state","linkStatus"}) { prior.erase(key); current.erase(key); }
                if(prior!=current) throw std::invalid_argument("Host artifact is ambiguous; choose reportTarget: "+node);
            } else selected=Observation{report,artifact};
        }
    }
    if(!selected) throw std::invalid_argument("No completed host artifact matches node, sourceConfiguration and hostTarget: "+node);
    return std::move(*selected);
}
std::set<string> host_closure(const Json& report,const string& root) {
    if(!report.contains("graph") || !report.at("graph").contains("nodes"))
        throw std::invalid_argument("Host runtime companions require an actual native dependency graph");
    std::map<string,Json> nodes;
    for(const auto& node:report.at("graph").at("nodes")) nodes.emplace(text(node,"id"),node);
    std::set<string> result; Strings pending{root};
    while(!pending.empty()) {
        const auto id=pending.back(); pending.pop_back();
        if(!result.insert(id).second) continue;
        const auto found=nodes.find(id);
        if(found==nodes.end() || found->second.value("role",string{})!="host")
            throw std::invalid_argument("Host runtime closure lacks an explicit host graph node: "+id);
        const auto dependencies=found->second.value("runtimeDependencies",Strings{});
        pending.insert(pending.end(),dependencies.begin(),dependencies.end());
    }
    return result;
}
}
Result<PackageLayoutExport> attach_layout_host_tools(const NativePackageLayout& layout,
    PackageLayoutExport base,const std::vector<Json>& reports) {
    const auto fail=[](string message)->Result<PackageLayoutExport> {
        return std::unexpected(Error{"cps-layout-host-tools",std::move(message),{}});
    };
    if(layout.host_tools.empty()) return base;
    try {
        const PackageLayoutDocument* primary=nullptr;
        std::vector<std::pair<Path,Json>> supplements;
        std::vector<PackageLayoutDocument> extra;
        for(const auto& document:base.documents) {
            if(document.destination==layout.descriptor) primary=&document;
            else if(document.document.contains("components"))
                supplements.emplace_back(layout.prefix/document.destination,document.document);
            else extra.push_back(document);
        }
        if(!primary) return fail("Host tool attachment has no owning primary CPS document");
        auto merged=merge_documents(primary->document,supplements);
        if(!merged) return std::unexpected(merged.error());
        Json description=std::move(*merged);
        std::set<string> destinations;
        for(const auto& file:base.install_manifest.at("files")) destinations.insert(text(file,"destination"));
        for(const auto& document:base.documents) destinations.insert(document.destination.generic_string());
        auto manifest_destination=layout.descriptor; manifest_destination.replace_extension(".install.json");
        destinations.insert(manifest_destination.generic_string());
        Json tools=Json::array(),host_targets=Json::array();
        std::map<string,std::vector<Json>> source_records;
        std::set<string> tool_components;
        std::map<string,std::size_t> shared_host_runtime;
        const auto own_file=[&](const Json& artifact,const Path& destination,const string& kind,
                               const string& component,const string& configuration) {
            InstallManifestOptions options{layout.package,layout.version,layout.prefix,layout.descriptor,
                {{path(text(artifact,"path")),destination,kind,component}}};
            auto planned=installation_plan(options);
            if(!planned) throw std::invalid_argument(planned.error().message);
            auto owning=owning_manifest(*planned);
            if(!owning) throw std::invalid_argument(owning.error().message);
            auto record=owning->at("files").front();
            record["configuration"]=configuration; record["sourceConfiguration"]=artifact.at("configuration");
            record["role"]="host"; record["target"]=artifact.at("target"); record["node"]=artifact.at("node");
            record["observedPackage"]=artifact.at("package"); record["observedVersion"]=artifact.at("version");
            if(artifact.contains("abi")) record["abi"]=artifact.at("abi");
            const auto installed=record.at("destination").get<string>();
            if(!destinations.insert(installed).second) {
                const auto shared=shared_host_runtime.find(installed);
                if(kind!="host-runtime" || shared==shared_host_runtime.end())
                    throw std::invalid_argument("Host tool delivery collides with another installed output");
                auto& existing=base.install_manifest["files"][shared->second];
                for(const char* field:{"source","kind","configuration","sourceConfiguration","role","target",
                                      "node","observedPackage","observedVersion","abi"})
                    if(existing.value(field,Json(nullptr))!=record.value(field,Json(nullptr)))
                        throw std::invalid_argument("Shared host runtime destination has a different source/configuration/ABI: "+installed);
                append(existing["components"],component);
                return;
            }
            if(kind=="host-runtime") {
                record["components"]=Strings{component};
                shared_host_runtime.emplace(installed,base.install_manifest.at("files").size());
            }
            base.install_manifest["files"].push_back(std::move(record));
        };
        for(const auto& declaration:layout.host_tools) {
            const auto node=text(declaration,"node"),component=text(declaration,"component"),configuration=text(declaration,"configuration");
            component_name(component); component_name(configuration);
            auto selected=select(reports,declaration,node,"tool");
            HostToolExportSpec spec;
            spec.node=node; spec.package=layout.package; spec.component=component;
            spec.destination=path(text(declaration,"destination")); spec.source_configuration=text(declaration,"sourceConfiguration");
            spec.configuration=configuration; spec.host_platform=declaration.value("hostPlatform",Json::object());
            auto observed=select_host_tool_artifact(spec,selected.report);
            if(!observed) return std::unexpected(observed.error());
            auto& components=description["components"];
            if(components.contains(component) && !tool_components.contains(component))
                return fail("Host tool component collides with an existing target/public component: "+component);
            tool_components.insert(component);
            auto& tool=components[component]; tool["type"]="executable";
            auto& attributes=tool["configurations"][configuration];
            if(attributes.contains("location")) return fail("Host tool component/configuration is declared more than once");
            attributes["location"]=observed->relocatable_path;
            Json identity{{"role","host"},{"target",observed->host_target},{"platform",observed->host_platform},
                {"node",node},{"sourceConfiguration",observed->source_configuration},
                {"observedPackage",selected.artifact.at("package")},{"observedVersion",selected.artifact.at("version")}};
            if(selected.artifact.contains("abi")) identity["abi"]=selected.artifact.at("abi");
            attributes["x_cx_host_tool"]=identity;
            own_file(selected.artifact,observed->destination,"tool",component,configuration);
            source_records[configuration].push_back(selected.artifact);
            Json record=observed->source_record; record["identity"]=identity;
            record["runtime"]=Json::array();
            if(declaration.contains("runtime")) {
                if(!declaration.at("runtime").is_array() || declaration.at("runtime").size()>4096)
                    return fail("Host runtime must be a bounded explicit companion array");
                const auto closure=host_closure(selected.report,node);
                for(const auto& runtime:declaration.at("runtime")) {
                    const auto dependency=text(runtime,"node");
                    if(!closure.contains(dependency) || dependency==node)
                        return fail("Host runtime companion is not an actual dependency of the selected tool");
                    auto requirements=declaration;
                    requirements.erase("observedPackage"); requirements.erase("observedVersion");
                    auto companion=select(reports,requirements,dependency,"host-runtime");
                    const auto left=selected.artifact.value("abi",Json::object()),right=companion.artifact.value("abi",Json::object());
                    if(left.value("family",string{})=="msvc") for(const char* field:{"family","target","toolsetVersion","sdkVersion","runtime","configuration"})
                        if(!left.contains(field) || !right.contains(field) || left.at(field)!=right.at(field))
                            return fail("Host DLL companion differs from the tool's actual MSVC ABI");
                    const auto destination=path(text(runtime,"destination"));
                    own_file(companion.artifact,destination,"host-runtime",component,configuration);
                    source_records[configuration].push_back(companion.artifact);
                    record["runtime"].push_back({{"node",dependency},{"source",companion.artifact.at("path")},
                        {"destination",destination.generic_string()},{"target",companion.artifact.at("target")}});
                }
            }
            attributes["x_cx_host_runtime"]=Json::array();
            for(auto public_runtime:record.at("runtime")) {
                public_runtime.erase("source");
                public_runtime["location"]="@prefix@/"+public_runtime.at("destination").get<string>();
                public_runtime.erase("destination");
                attributes["x_cx_host_runtime"].push_back(std::move(public_runtime));
            }
            tools.push_back(std::move(record)); append(host_targets,identity);
            append(description["configurations"],configuration);
            if(declaration.value("includeInDefaultComponents",false)) append(description["default_components"],component);
            for(const auto& attached:declaration.value("attachToComponents",Strings{})) {
                if(attached==component || !components.contains(attached)) return fail("Host tool attachment must name another declared component");
                auto& target=components[attached];
                auto& compile=target["configurations"][configuration]["compile_requires"];
                if(compile.is_null() && target.contains("compile_requires")) compile=target.at("compile_requires");
                append(compile,layout.package+":"+component+"@@");
            }
        }
        auto split=export_split_documents(description);
        if(!split) return std::unexpected(split.error());
        std::vector<PackageLayoutDocument> documents;
        for(auto& [filename,document]:*split) {
            std::vector<Json> sources;
            const auto configuration=document.value("configuration",string{});
            for(const auto& original:base.documents) if(original.document.value("configuration",string{})==configuration)
                sources.insert(sources.end(),original.sources.begin(),original.sources.end());
            const auto found=source_records.find(configuration);
            if(found!=source_records.end()) sources.insert(sources.end(),found->second.begin(),found->second.end());
            documents.push_back({layout.descriptor.parent_path()/path(filename),std::move(document),std::move(sources)});
        }
        documents.insert(documents.end(),std::make_move_iterator(extra.begin()),std::make_move_iterator(extra.end()));
        base.documents=std::move(documents);
        base.install_manifest["components"]=description.at("components");
        base.install_manifest["configurations"]=description.at("configurations");
        base.install_manifest["tools"]=std::move(tools); base.install_manifest["hostTargets"]=std::move(host_targets);
        const auto previous=base.install_manifest.value("documents",Json::array());
        base.install_manifest["documents"]=Json::array();
        for(const auto& document:base.documents) {
            auto prior=std::find_if(previous.begin(),previous.end(),[&](const Json& item) {
                return item.value("destination",string{})==document.destination.generic_string();
            });
            Json record=prior==previous.end()?Json{{"destination",document.destination.generic_string()},{"kind","descriptor"}}:*prior;
            if(document.document.contains("configuration")) record["configuration"]=document.document.at("configuration");
            base.install_manifest["documents"].push_back(std::move(record));
        }
        return base;
    } catch(const std::exception& failure) { return fail(failure.what()); }
}
}
