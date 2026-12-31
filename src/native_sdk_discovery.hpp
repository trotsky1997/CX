// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "native_cxc_profile.hpp"
#include "native_runtime_obligation.hpp"
#include "native_sdk_component_available.hpp"
#include "native_sdk_module_paths.hpp"
#include "native_sdk_runtime_paths.hpp"
#include <algorithm>
#include <cstdint>

namespace cx {
inline bool native_sdk_capability(const Json& info) {
    try {
        return info.value("backend",string{})=="native" &&
               info.value("sdkDiscoverySchema",string{})=="cxc.native-sdk-discovery.v1" &&
               info.value("sdkAssemblyScope",string{})=="native-sdk-components-v1" &&
               info.value("corePackagingScope",string{})=="native-core-package-v1";
    }catch(const Json::exception&){return false;}
}

// A selected SDK driver is exactly PREFIX/bin/cxc, not an arbitrary
// executable disguised as another prefix. The producer inspects the
// actual running driver and target manifest; the caller binds its result
// to this same selected canonical path.
inline std::optional<Path> native_sdk_prefix(const Path& driver) {
    if(!driver.is_absolute() || driver.filename()!="cxc" ||
       driver.parent_path().filename()!="bin" || driver!=driver.lexically_normal())return {};
    std::error_code ec;
    const auto canonical=fs::canonical(driver,ec);
    if(ec || canonical!=driver || !fs::is_regular_file(driver,ec) || ec)return {};
    return driver.parent_path().parent_path();
}

// Canonical selected closure, not an ambient installed-component scan.
// cx.sdk and the public Core profile are independently selected packages.
inline Strings native_sdk_components(const Strings& requested) {
    if(requested.size()==1 && requested[0]=="freestanding-runtime")return native_selected_runtime_components();
    std::set<string> seen;
    for(const auto& name:requested)
        if((name!="core" && name!="modules" && name!="core-headers" && name!="core-module" && name!="system" && name!="network") ||
           !seen.insert(name).second)
            fail("sdk","select each supported Native SDK component once");
    if(seen.contains("modules")&&(seen.contains("core-headers")||seen.contains("core-module")))
        fail("sdk","cx.sdk modules and cx.core packaging are separate installed profiles");
    if(seen.contains("system")&&(seen.contains("modules")||seen.contains("core-headers")||seen.contains("core-module")))
        fail("sdk","system is a separate installed Native SDK profile");
    if(seen.contains("network")&&(seen.contains("system")||seen.contains("modules")||seen.contains("core-headers")||seen.contains("core-module")))
        fail("sdk","network is a separate installed Native SDK profile");
    Strings selected{"core"};
    if(seen.contains("modules"))selected.push_back("modules");
    if(seen.contains("core-headers")||seen.contains("core-module"))selected.push_back("core-headers");
    if(seen.contains("core-module"))selected.push_back("core-module");
    if(seen.contains("system"))selected.push_back("system");
    if(seen.contains("network"))selected.push_back("network");
    return selected;
}
inline bool native_sdk_selected(const Strings& selected,const string& name) {
    return std::find(selected.begin(),selected.end(),name)!=selected.end();
}
inline Strings native_sdk_installed(const string& profile) {
    if(profile=="native-minimal")return {"core"};
    if(profile=="native-modular")return {"core","modules"};
    if(profile=="native-core-headers")return {"core","core-headers"};
    if(profile=="native-core-module")return {"core","core-headers","core-module"};
    if(profile=="native-system")return {"core","system"};
    if(profile=="native-network")return {"core","network"};
    if(profile=="native-freestanding-runtime")return native_selected_runtime_components();
    return {};
}
inline bool native_sdk_headers_requested(const Plan& plan) {
    for(const auto& [id,node]:plan.nodes)
        if(node.cfg.value("native",Json::object()).value("sdkComponent",string{})=="core-headers")return true;
    return false;
}
inline bool native_sdk_runtime_requested(const Plan& plan,const string& component) {
    for(const auto& [id,node]:plan.nodes)
        if(node.cfg.value("native",Json::object()).value("sdkComponent",string{})==component)return true;
    return false;
}
inline bool native_sdk_system_requested(const Plan& plan) { return native_sdk_runtime_requested(plan,"system"); }
inline bool native_sdk_network_requested(const Plan& plan) { return native_sdk_runtime_requested(plan,"network"); }
inline void native_sdk_runtime_application(const Plan& plan,const Options& opt,const string& component) {
    if(!native_sdk_runtime_requested(plan,component)||plan.target.id!="linux-x64"||!opt.offline||
       opt.execution_mode!="ordinary-native"||plan.roots.size()!=1||plan.nodes.size()!=1||
       (opt.command!="build"&&opt.command!="run"))
        fail("sdk","Native "+component+" foundation requires an explicit ordinary-native --offline local application");
    const auto& app=plan.nodes.at(plan.roots.front());
    const auto& n=app.cfg.at("native");
    if(app.is_host||!app.registry.is_null()||!app.deps.empty()||!app.private_deps.empty()||
       !app.dev_deps.empty()||!app.tools.empty()||n.value("kind",string{})!="app"||
       n.value("sdkComponent",string{})!=component||n.value("modules",false))
        fail("sdk","unsupported selected Native "+component+" application");
}
inline void native_sdk_system_application(const Plan& plan,const Options& opt) { native_sdk_runtime_application(plan,opt,"system"); }
inline void native_sdk_network_application(const Plan& plan,const Options& opt) { native_sdk_runtime_application(plan,opt,"network"); }
inline void native_sdk_append_runtime(Strings& args,const Json& sdk,const string& component) {
    if(native_sdk_selected(sdk.at("selectedComponents").get<Strings>(),component))
        args.push_back("--sdk-component="+component);
    else fail("sdk",component+" foundation was not selected from the actual Native SDK");
}
inline void native_sdk_append_system(Strings& args,const Json& sdk) { native_sdk_append_runtime(args,sdk,"system"); }
inline void native_sdk_append_core_headers(Strings& args,const Json& sdk) {
    if(native_sdk_selected(sdk.at("selectedComponents").get<Strings>(),"core-headers"))
        args.push_back("--sdk-component=core-headers");
    else fail("sdk","public Core headers were not selected from the actual Native SDK");
}
inline std::optional<Json> native_sdk_report(std::string_view bytes,const Path& prefix,
                                              const Path& driver,std::string_view version,const Strings& selected={"core"}) {
    if(bytes.empty() || bytes.size()>1024*1024 || !prefix.is_absolute() ||
       driver!=prefix/"bin/cxc")return {};
    bool duplicate=false;
    std::vector<std::set<string>> members;
    auto callback=[&](int,Json::parse_event_t event,Json& value) {
        switch(event) {
        case Json::parse_event_t::object_start:members.push_back(std::set<std::string>{});break;
        case Json::parse_event_t::key:
            if(!members.back().insert(value.get<string>()).second)duplicate=true;
            break;
        case Json::parse_event_t::object_end:members.pop_back();break;
        default:break;
        }
        return true;
    };
    auto report=Json::parse(bytes,callback,false);
    if(duplicate || !report.is_object())return {};
    try {
        if(report.at("schema")!="cxc.native-sdk-discovery.v1" ||
           report.at("scope")!="native-sdk-layout-v1" || report.at("accepted")!=true ||
           report.at("backend")!="native" || report.at("frontend")!="CXCfronted" ||
           report.at("assemblyScope")!="native-sdk-components-v1" || !native_runtime_descriptor_view_is(report.at("version"),version) ||
           report.at("host")!="linux" || report.at("target")!="linux-x64" ||
           report.at("triple")!="x86_64-pc-linux-gnu" || report.at("abi")!="x86-64-sysv-itanium" ||
           report.at("objectFormat")!="elf64" || !report.at("pointerBytes").is_number_unsigned() ||
           !report.at("longBytes").is_number_unsigned() || report.at("pointerBytes")!=8 ||
           report.at("longBytes")!=8 || report.at("driverIdentity")!="same-file" ||
           !native_runtime_descriptor_text_is(report.at("root"),prefix.generic_string()) ||
           !native_runtime_descriptor_text_is(report.at("driver"),driver.generic_string()) ||
           !native_runtime_descriptor_text_is(report.at("manifest"),(prefix/"share/cxc/sdk.json").generic_string()) ||
           !native_runtime_descriptor_text_is(report.at("sysroot"),(prefix/"sysroot").generic_string()))return {};
        const auto profile=report.at("profile").get<string>();
        const auto installed=native_sdk_installed(profile);
        if(installed.empty()||selected.empty()||!native_runtime_descriptor_list_is(report.at("installedComponents"),installed) ||
           !native_runtime_descriptor_list_is(report.at("selectedComponents"),selected))return {};
        for(const auto& name:selected)if(!native_sdk_selected(installed,name))return {};
        const bool runtime=profile=="native-freestanding-runtime";
        if(runtime && !native_selected_runtime_components_match(selected))return {};
        if(runtime && !native_runtime_component_discovery(report,prefix))return {};
        const bool modules=native_sdk_selected(selected,"modules"),
                   core_headers=native_sdk_selected(selected,"core-headers"),
                   core_module=native_sdk_selected(selected,"core-module"),
                   system=native_sdk_selected(selected,"system"), network=native_sdk_selected(selected,"network");
        if(selected.front()!="core" || (core_module&&!core_headers) ||
           (modules&&(core_headers||core_module)) || (system&&(modules||core_headers||core_module)) || (network&&(system||modules||core_headers||core_module)))return {};
        const auto& components=report.at("components");
        if(!components.is_object() || components.size()!=std::size_t(7+(modules?1:0)+(core_headers?1:0)+(core_module?1:0)+(system?1:0)+(network?1:0)+(runtime?std::size(native_scoped_runtime_components):0)))return {};
        const auto available=[&](const char* name,const char* kind,const Path& location){
            const auto& c=components.at(name);
            return native_sdk_component_available(c,kind,location);
        };
        if(!available("driver","file",driver) || !available("frontend","in-process",driver) ||
           !available("linker","in-process",driver) || !available("runtime","in-process",driver) ||
           !available("sysroot","directory",prefix/"sysroot"))return {};
        if(!available("headers","directory",prefix/"sysroot/usr/include") ||
           !available("libraries","archive",prefix/"sysroot/usr/lib/libcxrt-minimal.a"))return {};
        if(modules) {
            const auto& m=components.at("modules");
            const auto base=prefix/"sysroot/usr/lib/cxc/modules";
            if(m.at("available")!=true || m.at("kind")!="native-bmi-object" || m.at("module")!="cx.sdk" ||
               !native_sdk_module_paths_match(m,base) ||
               !m.at("cxxEdition").is_number_unsigned() || m.at("cxxEdition")!=23 ||
               !m.at("exportedFunctions").is_number_unsigned() || m.at("exportedFunctions")!=2 ||
               !m.at("bmiBytes").is_number_unsigned() || m.at("bmiBytes")==0 ||
               !m.at("objectBytes").is_number_unsigned() || m.at("objectBytes")==0)return {};
            const auto& records=m.at("exportRecords");
            if(!records.is_array() || records.size()!=2)return {};
            std::set<string> names;
            for(const auto& record:records) {
                const auto name=record.at("name").get<string>();
                if((name!="cx_sdk_min" && name!="cx_sdk_max") || !names.insert(name).second ||
                   !native_runtime_descriptor_text_is(record.at("symbol"),name) || record.at("returnType")!="i32" ||
                   !native_runtime_descriptor_list_is(record.at("parameterTypes"),Strings{"i32","i32"}) || record.at("linkage")!="C" ||
                   record.at("attachment")!="global-module" || record.at("noexcept")!=true ||
                   !record.at("file").is_string() || record.at("file").get_ref<const string&>().empty() ||
                   !record.at("line").is_number_unsigned() || record.at("line")==0 ||
                   !record.at("column").is_number_unsigned() || record.at("column")==0)return {};
            }
        }
        if(core_headers) {
            const auto& h=components.at("core-headers");
            const auto include=prefix/"sysroot/usr/lib/cxc/core-headers/include";
            if(h.at("available")!=true||h.at("kind")!="directory"||!native_runtime_descriptor_text_is(h.at("path"),include.generic_string())||
               !h.at("headerFiles").is_number_unsigned()||h.at("headerFiles")!=25||
               !h.at("headerExtentBytes").is_number_unsigned()||h.at("headerExtentBytes")==0||
               h.at("headerExtentBytes").get<std::uint64_t>()>16ull*1024*1024)return {};
        }
        if(core_module) {
            const auto& m=components.at("core-module");
            const auto base=prefix/"sysroot/usr/lib/cxc/modules";
            if(m.at("available")!=true||m.at("kind")!="native-bmi-object"||m.at("module")!="cx.core"||
               !native_sdk_core_module_paths_match(m,base)||
               !m.at("cxxEdition").is_number_unsigned()||m.at("cxxEdition")!=23||
               !m.at("exportedFunctions").is_number_unsigned()||m.at("exportedFunctions")!=2||
               !m.at("bmiBytes").is_number_unsigned()||m.at("bmiBytes")==0||
               !m.at("objectBytes").is_number_unsigned()||m.at("objectBytes")==0)return {};
            const auto& records=m.at("exportRecords");
            if(!records.is_array()||records.size()!=2)return {};
            std::set<string> names;
            for(const auto& record:records) {
                const auto name=record.at("name").get<string>();
                if((name!="cx_core_byte_in_range"&&name!="cx_core_capacity_in_range")||!names.insert(name).second||
                   !native_runtime_descriptor_text_is(record.at("symbol"),name)||record.at("returnType")!="bool"||
                   !native_runtime_descriptor_list_is(record.at("parameterTypes"),(name=="cx_core_byte_in_range"?Strings{"u32"}:Strings{"i32"}))||
                   record.at("linkage")!="C"||record.at("attachment")!="global-module"||record.at("noexcept")!=true||
                   !record.at("file").is_string()||record.at("file").get_ref<const string&>().empty()||
                   !record.at("line").is_number_unsigned()||record.at("line")==0||
                   !record.at("column").is_number_unsigned()||record.at("column")==0)return {};
            }
        }
        if(system) {
            const auto& m=components.at("system");
            const auto base=prefix/"sysroot/usr/lib/cxc/system";
            if(m.at("available")!=true||m.at("kind")!="native-system-runtime"||
               !native_sdk_system_paths_match(m,base)||
               !m.at("headerExtentBytes").is_number_unsigned()||m.at("headerExtentBytes")==0||
               m.at("headerExtentBytes").get<std::uint64_t>()>1024ull*1024||
               !m.at("archiveBytes").is_number_unsigned()||m.at("archiveBytes")==0||
               m.at("archiveBytes").get<std::uint64_t>()>16ull*1024*1024||
               !m.at("archiveMembers").is_number_unsigned()||m.at("archiveMembers")!=1)return {};
        }
        if(network) {
            const auto& m=components.at("network");
            const auto base=prefix/"sysroot/usr/lib/cxc/network";
            if(m.at("available")!=true||m.at("kind")!="native-loopback-runtime"||
               !native_sdk_network_paths_match(m,base)||
               !m.at("headerExtentBytes").is_number_unsigned()||m.at("headerExtentBytes")==0||
               m.at("headerExtentBytes").get<std::uint64_t>()>1024ull*1024||
               !m.at("archiveBytes").is_number_unsigned()||m.at("archiveBytes")==0||
               m.at("archiveBytes").get<std::uint64_t>()>16ull*1024*1024||
               !m.at("archiveMembers").is_number_unsigned()||m.at("archiveMembers")!=1)return {};
        }
        const auto& capabilities=report.at("capabilities");
        if(profile=="native-system"||system) {
            if(capabilities.at("systemFoundationScope")!="native-system-foundation-v1")return {};
        }
        if(profile=="native-network"||network) {
            if(capabilities.at("networkFoundationScope")!="native-loopback-foundation-v1")return {};
        }
        if(capabilities.at("nativeCompile")!=true ||
           capabilities.at("sdkAssemblyScope")!="native-sdk-components-v1" ||
           capabilities.at("corePackagingScope")!="native-core-package-v1" ||
           capabilities.at("strictScope")!="native-runtime-scope-v1" ||
           capabilities.at("strictRuleScope")!="native-language-rules-v1" ||
           capabilities.at("linkProofScope")!="native-link-scope-v1" ||
           capabilities.at("runtimeModel")!="course-initial-thread" ||
           capabilities.at("staticTls")!=true ||
           capabilities.at("moduleProviderScope")!="native-module-provider-v1" ||
           capabilities.at("moduleImporterScope")!="native-module-importer-v1" ||
           capabilities.at("moduleBatchScope")!="native-module-batch-v1" ||
           capabilities.at("tuDependencyScope")!="native-tu-dependencies-v1" ||
           capabilities.at("typedFactsScope")!="native-typed-facts-v1" ||
           capabilities.at("diagnosticFactsScope")!="native-production-diagnostics-v1" ||
           capabilities.at("ownershipSummaryScope")!="native-interprocedural-ownership-v1")return {};
        for(const auto* name:{"manifestBytes","pathProbes","driverBytes","headerFiles","archiveBytes","archiveMembers"}){
            const auto& count=report.at("work").at(name);
            if(!count.is_number_unsigned() || count==0)return {};
        }
        const auto& work=report.at("work");
        if(work.at("headerFiles")!=10 || work.at("archiveMembers")!=2)return {};
        for(const char* key:{"moduleBmiBytes","moduleObjectBytes","moduleRecords"})
            if(!work.at(key).is_number_unsigned())return {};
        if(modules) {
            const auto& m=components.at("modules");
            if(work.at("moduleBmiBytes")!=m.at("bmiBytes") || work.at("moduleObjectBytes")!=m.at("objectBytes") ||
               work.at("moduleRecords")!=m.at("exportedFunctions"))return {};
        }else if(work.at("moduleBmiBytes")!=0 || work.at("moduleObjectBytes")!=0 || work.at("moduleRecords")!=0)return {};
        for(const char* key:{"coreHeaderFiles","coreHeaderBytes","coreModuleBmiBytes","coreModuleObjectBytes","coreModuleRecords"})
            if(!work.at(key).is_number_unsigned())return {};
        if(work.at("coreHeaderFiles")!=(core_headers?25:0)||work.at("coreHeaderBytes")!=0)return {};
        if(core_module){
            const auto& m=components.at("core-module");
            if(work.at("coreModuleBmiBytes")!=m.at("bmiBytes")||
               work.at("coreModuleObjectBytes")!=m.at("objectBytes")||
               work.at("coreModuleRecords")!=m.at("exportedFunctions"))return {};
        }else if(work.at("coreModuleBmiBytes")!=0||work.at("coreModuleObjectBytes")!=0||work.at("coreModuleRecords")!=0)return {};
        // A discovered system profile reports its optional work even when
        // only base core was selected. Do not request or inspect that payload.
        if(profile=="native-system" || system || work.contains("systemHeaderFiles") ||
           work.contains("systemHeaderBytes") || work.contains("systemArchiveBytes") ||
           work.contains("systemArchiveMembers")) {
            for(const char* key:{"systemHeaderFiles","systemHeaderBytes","systemArchiveBytes","systemArchiveMembers"})
                if(!work.at(key).is_number_unsigned())return {};
            if(work.at("systemHeaderBytes")!=0||work.at("systemHeaderFiles")!=(system?1:0))return {};
            if(system) {
                const auto& m=components.at("system");
                if(work.at("systemArchiveBytes")!=m.at("archiveBytes")||
                   work.at("systemArchiveMembers")!=m.at("archiveMembers"))return {};
            }else if(work.at("systemArchiveBytes")!=0||work.at("systemArchiveMembers")!=0)return {};
        }
        if(profile=="native-network" || network || work.contains("networkHeaderFiles") ||
           work.contains("networkHeaderBytes") || work.contains("networkArchiveBytes") ||
           work.contains("networkArchiveMembers")) {
            for(const char* key:{"networkHeaderFiles","networkHeaderBytes","networkArchiveBytes","networkArchiveMembers"})
                if(!work.at(key).is_number_unsigned())return {};
            if(work.at("networkHeaderBytes")!=0||work.at("networkHeaderFiles")!=(network?1:0))return {};
            if(network) {
                const auto& m=components.at("network");
                if(work.at("networkArchiveBytes")!=m.at("archiveBytes")||
                   work.at("networkArchiveMembers")!=m.at("archiveMembers"))return {};
            }else if(work.at("networkArchiveBytes")!=0||work.at("networkArchiveMembers")!=0)return {};
        }
        return report;
    }catch(const Json::exception&){return {};}
}
// The actual CXC invocation consumes only the acknowledged installed
// sysroot/closure, never a guessed host path.
inline string native_sdk_sysroot_argument(const Json& sdk) {
    if(!sdk.is_object() || !sdk.contains("sysroot") || !sdk.at("sysroot").is_string())
        fail("sdk", "missing accepted installed Native SDK sysroot");
    return "--sysroot="+sdk.at("sysroot").get<string>();
}
struct NativeSdkSelection { NativeCxcIdentity identity; Json report; };
NativeSdkSelection discover_native_sdk(const Path& driver,const string& target,const Strings& components);
int native_sdk_show(const Options& opt,const Strings& components);
}
