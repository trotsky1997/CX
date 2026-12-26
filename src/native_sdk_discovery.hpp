// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "native_cxc_profile.hpp"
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
    std::set<string> seen;
    for(const auto& name:requested)
        if((name!="core" && name!="modules" && name!="core-headers" && name!="core-module") ||
           !seen.insert(name).second)
            fail("sdk","select each supported Native SDK component once");
    if(seen.contains("modules")&&(seen.contains("core-headers")||seen.contains("core-module")))
        fail("sdk","cx.sdk modules and cx.core packaging are separate installed profiles");
    Strings selected{"core"};
    if(seen.contains("modules"))selected.push_back("modules");
    if(seen.contains("core-headers")||seen.contains("core-module"))selected.push_back("core-headers");
    if(seen.contains("core-module"))selected.push_back("core-module");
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
    return {};
}
inline bool native_sdk_headers_requested(const Plan& plan) {
    for(const auto& [id,node]:plan.nodes)
        if(node.cfg.value("native",Json::object()).value("sdkComponent",string{})=="core-headers")return true;
    return false;
}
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
        case Json::parse_event_t::object_start:members.emplace_back();break;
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
           report.at("assemblyScope")!="native-sdk-components-v1" || report.at("version")!=version ||
           report.at("host")!="linux" || report.at("target")!="linux-x64" ||
           report.at("triple")!="x86_64-pc-linux-gnu" || report.at("abi")!="x86-64-sysv-itanium" ||
           report.at("objectFormat")!="elf64" || !report.at("pointerBytes").is_number_unsigned() ||
           !report.at("longBytes").is_number_unsigned() || report.at("pointerBytes")!=8 ||
           report.at("longBytes")!=8 || report.at("driverIdentity")!="same-file" ||
           report.at("root")!=prefix.generic_string() ||
           report.at("driver")!=driver.generic_string() ||
           report.at("manifest")!=(prefix/"share/cxc/sdk.json").generic_string() ||
           report.at("sysroot")!=(prefix/"sysroot").generic_string())return {};
        const auto profile=report.at("profile").get<string>();
        const auto installed=native_sdk_installed(profile);
        if(installed.empty()||selected.empty()||report.at("installedComponents")!=installed ||
           report.at("selectedComponents")!=selected)return {};
        for(const auto& name:selected)if(!native_sdk_selected(installed,name))return {};
        const bool modules=native_sdk_selected(selected,"modules"),
                   core_headers=native_sdk_selected(selected,"core-headers"),
                   core_module=native_sdk_selected(selected,"core-module");
        if(selected.front()!="core" || (core_module&&!core_headers) ||
           (modules&&(core_headers||core_module)))return {};
        const auto& components=report.at("components");
        if(!components.is_object() || components.size()!=7+(modules?1:0)+(core_headers?1:0)+(core_module?1:0))return {};
        const auto available=[&](const char* name,const char* kind,const Path& location){
            const auto& c=components.at(name);
            return c.at("available")==true && c.at("kind")==kind &&
                   c.at("path")==location.generic_string();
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
               m.at("bmi")!=(base/"cx.sdk.bmi").generic_string() ||
               m.at("obj")!=(base/"cx.sdk.obj").generic_string() ||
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
                   record.at("symbol")!=name || record.at("returnType")!="i32" ||
                   record.at("parameterTypes")!=Strings{"i32","i32"} || record.at("linkage")!="C" ||
                   record.at("attachment")!="global-module" || record.at("noexcept")!=true ||
                   !record.at("file").is_string() || record.at("file").get_ref<const string&>().empty() ||
                   !record.at("line").is_number_unsigned() || record.at("line")==0 ||
                   !record.at("column").is_number_unsigned() || record.at("column")==0)return {};
            }
        }
        if(core_headers) {
            const auto& h=components.at("core-headers");
            const auto include=prefix/"sysroot/usr/lib/cxc/core-headers/include";
            if(h.at("available")!=true||h.at("kind")!="directory"||h.at("path")!=include.generic_string()||
               !h.at("headerFiles").is_number_unsigned()||h.at("headerFiles")!=25||
               !h.at("headerExtentBytes").is_number_unsigned()||h.at("headerExtentBytes")==0||
               h.at("headerExtentBytes").get<std::uint64_t>()>16ull*1024*1024)return {};
        }
        if(core_module) {
            const auto& m=components.at("core-module");
            const auto base=prefix/"sysroot/usr/lib/cxc/modules";
            if(m.at("available")!=true||m.at("kind")!="native-bmi-object"||m.at("module")!="cx.core"||
               m.at("bmi")!=(base/"cx.core.bmi").generic_string()||
               m.at("obj")!=(base/"cx.core.obj").generic_string()||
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
                   record.at("symbol")!=name||record.at("returnType")!="bool"||
                   record.at("parameterTypes")!=(name=="cx_core_byte_in_range"?Strings{"u32"}:Strings{"i32"})||
                   record.at("linkage")!="C"||record.at("attachment")!="global-module"||record.at("noexcept")!=true||
                   !record.at("file").is_string()||record.at("file").get_ref<const string&>().empty()||
                   !record.at("line").is_number_unsigned()||record.at("line")==0||
                   !record.at("column").is_number_unsigned()||record.at("column")==0)return {};
            }
        }
        const auto& capabilities=report.at("capabilities");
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
        if(work.at("headerFiles")!=8 || work.at("archiveMembers")!=2)return {};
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
