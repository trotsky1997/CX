// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "native_sources.hpp"
#include <algorithm>

namespace cx {
inline bool native_module_provider_capability(const Json& info) {
    try {
        return info.value("backend",string{})=="native" &&
               info.value("moduleProviderScope",string{})=="native-module-provider-v1";
    }catch(const Json::exception&){return false;}
}
inline bool native_module_provider_requested(const Plan& plan) {
    for(const auto& [id,node]:plan.nodes)
        if(node.cfg.contains("native")) {
            const auto& n=node.cfg.at("native");
            if(n.value("modules",false) || n.contains("moduleInterfaces"))return true;
        }
    return false;
}
struct NativeModuleProvider { string name, source; int edition; };

// S17 is a deliberately narrow provider-only build. A public static
// module declaration identifies the provider, but no archive is claimed.
struct NativeModuleProviderPackage { Strings sources,exports,primaries; int edition; };
inline NativeModuleProviderPackage native_module_provider_package(const Node& node,const Options& opt,
    bool allow_module_dependencies=false,bool allow_support_sources=false,bool allow_multiple_primaries=false) {
    if(node.is_host || !node.registry.is_null() || (!allow_module_dependencies&&!node.deps.empty()) ||
       !node.tools.empty() || !node.dev_deps.empty() || !node.private_deps.empty())
        fail("module","Native module provider cannot have dependencies or host tools");
    const auto required=node.cfg.value("requires",Json::object());
    if(required.value("reflection",false) || required.value("contracts",false) ||
       !required.value("proposals",Json::array()).empty() ||
       node.cfg.value("toolchain",Json::object()).value("runtime",string("auto"))!="auto" ||
       !node.cfg.contains("native"))
        fail("module","unsupported Native module provider feature, runtime or configuration");
    const auto& n=node.cfg.at("native");
    if(n.value("kind",string{})!="static" || !n.value("modules",false) ||
       !n.contains("moduleInterfaces"))
        fail("module","Native module provider requires one PUBLIC static module interface");
    const auto sources=native_sources(n,opt.release).get<Strings>();
    const auto exports=node.cfg.value("exports",Strings{});
    if(sources.empty()||exports.empty()||(!allow_multiple_primaries&&exports.size()!=1)||
       std::set<string>(exports.begin(),exports.end()).size()!=exports.size()||
       std::find(exports.begin(),exports.end(),string{})!=exports.end()||
       std::set<string>(sources.begin(),sources.end()).size()!=sources.size())
        fail("module","Native module provider needs distinct selected sources and package.exports modules");
    const auto& interfaces=n.at("moduleInterfaces");
    if(!interfaces.is_object()||interfaces.size()!=exports.size())
        fail("module","Native module provider needs the declared PUBLIC primary interfaces");
    Strings primaries;
    for(const auto& [primary,scope]:interfaces.items()) {
        if(scope!="PUBLIC"||Path(primary).extension()!=".cppm"||std::find(sources.begin(),sources.end(),primary)==sources.end())
            fail("module","Native module provider needs the actual selected PUBLIC primary .cppm source");
        primaries.push_back(primary);
    }
    for(const auto& file:sources)if(!interfaces.contains(file)) {
        const auto ext=Path(file).extension();
        if(!allow_support_sources||(ext!=".cpp"&&ext!=".cc"&&ext!=".cxx"))
            fail("module","Native module provider support requires ordinary selected C++ sources");
    }
    static const std::set<string> allowed={"kind","output","outputDev","outputRelease","modules",
                                          "sources","sourcesRelease","moduleInterfaces"};
    for(const auto& [key,value]:n.items())
        if(!allowed.contains(key))
            fail("module","unsupported Native provider-only native."+key);
    const int edition=node.cfg.at("cpp").get<int>();
    if(edition!=20 && edition!=23 && edition!=26 && edition!=29)
        fail("module","Native module provider requires a supported C++20+ edition");
    return {sources,exports,primaries,edition};
}
inline NativeModuleProvider native_module_provider_node(const Node& node,const Options& opt,
    bool allow_module_dependencies=false,bool allow_support_sources=false) {
    const auto package=native_module_provider_package(node,opt,allow_module_dependencies,allow_support_sources,false);
    return {package.exports.front(),package.primaries.front(),package.edition};
}
inline NativeModuleProvider native_module_provider(const Plan& plan,const Options& opt) {
    if(opt.command!="build" || plan.roots.size()!=1 || plan.nodes.size()!=1 ||
       opt.execution_mode=="ordinary-module")
        fail("module","Native module provider requires a single local provider-only build; no run or importer");
    return native_module_provider_node(plan.nodes.at(plan.roots.front()),opt);
}

inline std::optional<Json> native_module_provider_report(std::string_view bytes,
    std::string_view name,int edition,const Path& source,const Path& object,const Path& bmi,
    std::uintmax_t objectBytes,std::uintmax_t bmiBytes) {
    if(bytes.empty() || bytes.size()>1024*1024 || objectBytes==0 || bmiBytes==0)return {};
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
        if(report.at("schema")!="cxc.native-module-provider.v1" ||
           report.at("scope")!="native-module-provider-v1" || report.at("accepted")!=true ||
           !report.at("module").is_string() || report.at("module").get_ref<const string&>()!=name ||
           report.at("target")!="linux-x64" ||
           report.at("source")!=source.generic_string() || report.at("object")!=object.generic_string() ||
           report.at("bmi")!=bmi.generic_string() || report.at("validatedBmi")!=true ||
           report.at("validatedObject")!=true || !report.at("cxxEdition").is_number_unsigned() ||
           report.at("cxxEdition")!=edition)return {};
        for(const auto* key:{"objectBytes","bmiBytes","exportedFunctions","privateFunctions","typedDeclarations"})
            if(!report.at(key).is_number_unsigned())return {};
        const auto exported=report.at("exportedFunctions").get<std::uint64_t>();
        const auto declarations=report.at("typedDeclarations").get<std::uint64_t>();
        if(report.at("objectBytes")!=objectBytes || report.at("bmiBytes")!=bmiBytes ||
           exported==0 || declarations<exported ||
           declarations-exported!=report.at("privateFunctions"))return {};
        const auto& records=report.at("exportRecords");
        if(!records.is_array() || records.size()!=report.at("exportedFunctions"))return {};
        std::set<string> symbols;
        for(const auto& record:records) {
            for(const auto* key:{"name","symbol","returnType","file"})
                if(!record.at(key).is_string() || record.at(key).get_ref<const string&>().empty())return {};
            if(!symbols.insert(record.at("symbol").get<string>()).second ||
               record.at("file")!=source.generic_string() || record.at("linkage")!="C" || record.at("attachment")!="global-module" ||
               !record.at("noexcept").is_boolean() ||
               !record.at("line").is_number_unsigned() || record.at("line")==0 ||
               !record.at("column").is_number_unsigned() || record.at("column")==0 ||
               !record.at("parameterTypes").is_array())return {};
            for(const auto& type:record.at("parameterTypes"))
                if(!type.is_string() || type.get_ref<const string&>().empty())return {};
        }
        return report;
    }catch(const Json::exception&){return {};}
}
}
