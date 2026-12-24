// SPDX-License-Identifier: Apache-2.0
#include "cps_external_runtime_inputs.hpp"
#include <algorithm>
#include <set>
#include <tuple>
#include <stdexcept>
namespace cx::cps {
namespace {
Error error(string message,const Path& source={}) { return {"cps-external-runtime",std::move(message),source}; }
string text(const Json& object,const char* key) {
    if(!object.contains(key) || !object.at(key).is_string() || object.at(key).get_ref<const string&>().empty())
        throw std::invalid_argument(string("External runtime relationship requires ")+key);
    const auto value=object.at(key).get<string>();
    if(value.find('\0')!=string::npos || value.find_first_of("\r\n")!=string::npos)
        throw std::invalid_argument("Invalid external runtime coordinate");
    return value;
}
bool below(const Path& root,const Path& file) {
    const auto relative=file.lexically_normal().lexically_relative(root.lexically_normal());
    if(relative.empty() || relative.is_absolute()) return false;
    for(const auto& part:relative) if(part=="..") return false;
    return relative!=".";
}
}
Result<std::vector<ExternalRuntimeInput>> external_runtime_inputs(
    const std::vector<NativePackageLayout>& layouts,const string& source_configuration,const string& target) {
    try {
        std::vector<ExternalRuntimeInput> result;
        std::set<std::tuple<string,string,string,string>> coordinates;
        for(const auto& layout:layouts) {
            if(!layout.external_runtime.is_array() || layout.external_runtime.size()>4096)
                return std::unexpected(error("externalRuntime must be a bounded explicit array"));
            for(const auto& entry:layout.external_runtime) {
                const auto source=text(entry,"sourceConfiguration"),selected_target=text(entry,"target");
                if(source!=source_configuration || selected_target!=target) continue;
                const auto descriptor=path(text(entry,"descriptor"));
                if(!descriptor.is_absolute() || u8(descriptor).find("://")!=string::npos)
                    return std::unexpected(error("External runtime descriptor must be an explicit absolute local path",descriptor));
                auto package=load_package(descriptor);
                if(!package) return std::unexpected(package.error());
                if(package->name!=text(entry,"package") ||
                   (entry.contains("version") && package->version!=text(entry,"version")))
                    return std::unexpected(error("External installed package identity differs from its relationship",descriptor));
                const auto configuration=text(entry,"configuration"),component=text(entry,"component"),node=text(entry,"node");
                auto selected=select_component(*package,component,{configuration},configuration);
                if(!selected) return std::unexpected(selected.error());
                if(selected->configuration!=configuration)
                    return std::unexpected(error("External runtime needs the explicitly selected installed configuration",descriptor));
                const auto& attrs=selected->attributes;
                if(attrs.contains("x_cx_native_target") && attrs.at("x_cx_native_target")!=target)
                    return std::unexpected(error("External runtime target differs from the native build",descriptor));
                const auto kind=attrs.value("type",string{});
                if(kind!="dylib" && kind!="archive" && kind!="interface" && kind!="symbolic")
                    return std::unexpected(error("External runtime relationship supports installed libraries and interfaces",descriptor));
                auto key=std::make_tuple(node,package->name,component,configuration);
                if(!coordinates.insert(key).second) {
                    const auto prior=std::find_if(result.begin(),result.end(),[&](const ExternalRuntimeInput& existing) {
                        return existing.node==node && existing.package.name==package->name &&
                            existing.selected.name==component && existing.selected.configuration==configuration;
                    });
                    if(prior==result.end() || prior->package.descriptor.lexically_normal()!=package->descriptor.lexically_normal())
                        return std::unexpected(error("External runtime coordinate is ambiguous",descriptor));
                    continue;
                }
                result.push_back({node,std::move(*package),std::move(*selected)});
            }
        }
        return result;
    } catch(const std::exception& failure) { return std::unexpected(error(failure.what())); }
}
Result<RuntimePlan> external_runtime_files(
    const std::vector<ExternalRuntimeInput>& inputs,const std::set<string>& reachable,
    const Resolution& resolution,const RuntimePlanOptions& options) {
    RuntimePlan result; result.configuration=options.configuration; result.target=options.target;
    try {
        for(const auto& input:inputs) {
            if(!reachable.contains(input.node)) continue;
            const bool selected=std::any_of(resolution.selected.begin(),resolution.selected.end(),[&](const Json& entry) {
                return entry.value("package",string{})==input.package.name &&
                    entry.value("component",string{})==input.selected.name &&
                    entry.value("configuration",string{})==input.selected.configuration &&
                    entry.value("runtime",false) &&
                    path(entry.value("descriptor",string{})).lexically_normal()==input.package.descriptor.lexically_normal();
            });
            if(!selected) return std::unexpected(error("Reachable external graph node is not selected by the actual CPS resolver",input.package.descriptor));
            auto usage=component_usage(input.package,input.selected,"cpp",options.windows);
            if(!usage) return std::unexpected(usage.error());
            auto plan=runtime_plan(*usage,options);
            if(!plan) return std::unexpected(plan.error());
            for(const auto& file:plan->files) {
                if(!below(input.package.prefix,file.source))
                    return std::unexpected(error("External runtime file must belong to the explicitly installed prefix",file.source));
                auto existing=std::find_if(result.files.begin(),result.files.end(),[&](const RuntimeFile& other) { return other.destination==file.destination; });
                if(existing!=result.files.end()) {
                    if(existing->source!=file.source) return std::unexpected(error("External installed runtime destinations collide",file.destination));
                } else result.files.push_back(file);
                const auto directory=file.source.parent_path();
                if(std::find(result.search_directories.begin(),result.search_directories.end(),directory)==result.search_directories.end())
                    result.search_directories.push_back(directory);
            }
        }
        return result;
    } catch(const std::exception& failure) { return std::unexpected(error(failure.what())); }
}
}
