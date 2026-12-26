// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "native_cxc_profile.hpp"

namespace cx {
inline bool native_sdk_capability(const Json& info) {
    try {
        return info.value("backend",string{})=="native" &&
               info.value("sdkDiscoverySchema",string{})=="cxc.native-sdk-discovery.v1" &&
               info.value("sdkAssemblyScope",string{})=="native-sdk-components-v1";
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

inline std::optional<Json> native_sdk_report(std::string_view bytes,const Path& prefix,
                                              const Path& driver,std::string_view version,bool modules=false) {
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
        if(profile!="native-minimal" && profile!="native-modular")return {};
        const Strings installed=profile=="native-modular"?Strings{"core","modules"}:Strings{"core"};
        const Strings selected=modules?Strings{"core","modules"}:Strings{"core"};
        if((modules && profile!="native-modular") || report.at("installedComponents")!=installed ||
           report.at("selectedComponents")!=selected)return {};
        const auto& components=report.at("components");
        if(!components.is_object() || components.size()!=(modules?8:7))return {};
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
        const auto& capabilities=report.at("capabilities");
        if(capabilities.at("nativeCompile")!=true ||
           capabilities.at("sdkAssemblyScope")!="native-sdk-components-v1" ||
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
inline bool native_sdk_select_modules(const Strings& components) {
    std::set<string> selected;
    for(const auto& name:components)
        if((name!="core" && name!="modules") || !selected.insert(name).second)
            fail("sdk","select each Native SDK component once: core or modules");
    return selected.contains("modules");
}
NativeSdkSelection discover_native_sdk(const Path& driver,const string& target,bool modules);
int native_sdk_show(const Options& opt,const Strings& components);
}
