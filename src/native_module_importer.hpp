// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_module_provider.hpp"
#include <cstdint>
#include <limits>

namespace cx {
inline bool native_module_importer_capability(const Json& info) {
    try {
        return info.value("backend",string{})=="native" &&
               info.value("moduleImporterScope",string{})=="native-module-importer-v1";
    }catch(const Json::exception&){return false;}
}
inline bool native_module_importer_requested(const Plan& plan) {
    if(plan.roots.size()!=1 || plan.nodes.size()!=2)return false;
    const auto& root=plan.nodes.at(plan.roots.front());
    if(!root.cfg.contains("native"))return false;
    const auto& n=root.cfg.at("native");
    return n.value("kind",string{})=="app" && n.value("modules",false);
}
struct NativeModuleImporter {
    NativeModuleProvider provider;
    string source,output,app;
};
inline NativeModuleImporter native_module_importer(const Plan& plan,const Options& opt) {
    if(!native_module_importer_requested(plan) || (opt.command!="build" && opt.command!="run"))
        fail("module","Native importer requires one local provider dependency and one application");
    const auto& app=plan.nodes.at(plan.roots.front());
    if(app.is_host || !app.registry.is_null() || app.deps.size()!=1 ||
       !app.tools.empty() || !app.dev_deps.empty() || !app.private_deps.empty() ||
       app.deps.front()==app.id || !plan.nodes.contains(app.deps.front()))
        fail("module","Native importer requires one explicit local provider dependency");
    const auto provider=native_module_provider_node(plan.nodes.at(app.deps.front()),opt);
    const auto& n=app.cfg.at("native");
    if(n.contains("moduleInterfaces") || app.cfg.contains("exports") ||
       app.cfg.at("cpp")!=provider.edition)
        fail("module","Native importer must use the provider's C++ edition and cannot declare another interface");
    static const std::set<string> allowed={"kind","output","outputDev","outputRelease",
                                          "modules","sources","sourcesRelease"};
    for(const auto& [key,value]:n.items())
        if(!allowed.contains(key))
            fail("module","unsupported Native importer native."+key);
    const auto sources=native_sources(n,opt.release).get<Strings>();
    if(sources.size()!=1 || (Path(sources.front()).extension()!=".cpp" &&
       Path(sources.front()).extension()!=".cc" && Path(sources.front()).extension()!=".cxx"))
        fail("module","Native importer needs exactly one ordinary C++ source");
    const auto output=n.value(opt.release ? "outputRelease" : "outputDev",n.value("output",string("application")));
    if(output.empty() || Path(output).filename()!=Path(output) || output=="." || output=="..")
        fail("module","Native importer requires a single local application output name");
    return {provider,sources.front(),output,app.id};
}
inline std::optional<Json> native_module_importer_report(std::string_view bytes,
    const std::vector<Json>& providers,int edition,const Path& source,const Path& object,std::uintmax_t objectBytes,
    bool batched=false) {
    if(bytes.empty() || bytes.size()>1024*1024 || objectBytes==0)return {};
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
        if(report.at("schema")!="cxc.native-module-importer.v1" ||
           report.at("scope")!="native-module-importer-v1" || report.at("accepted")!=true ||
           report.at("target")!="linux-x64" || report.at("source")!=source.generic_string() ||
           report.at("object")!=object.generic_string() || report.at("validatedBmis")!=true ||
           report.at("validatedObject")!=true || report.at("bodySafety")!="unproved" ||
           report.at("safety")!="ordinary-native" || !report.at("cxxEdition").is_number_unsigned() ||
           report.at("cxxEdition")!=edition || providers.empty() || providers.size()>32)return {};
        for(const auto* key:{"objectBytes","importRequests","modulesLoaded","moduleReuses","bmiBytes",
                             "bmiRecordsRead","importedFunctions","typedBindings","importedCalls"})
            if(!report.at(key).is_number_unsigned())return {};
        std::map<string,const Json*> expected;
        std::set<string> offered,selected;
        std::uint64_t bytes_total=0,records_total=0;
        for(const auto& provider:providers) {
            const auto name=provider.at("module").get<string>();
            const auto bytes=provider.at("bmiBytes").get<std::uint64_t>();
            const auto records=provider.at("exportedFunctions").get<std::uint64_t>();
            if(provider.at("cxxEdition")!=edition || name.empty() ||
               !expected.emplace(name,&provider).second || bytes>std::numeric_limits<std::uint64_t>::max()-bytes_total ||
               records>std::numeric_limits<std::uint64_t>::max()-records_total)return {};
            bytes_total+=bytes;records_total+=records;
            for(const auto& row:provider.at("exportRecords"))
                if(!offered.insert(row.at("symbol").get<string>()).second)return {};
        }
        const auto requests=report.at("importRequests").get<std::uint64_t>();
        const auto loaded=providers.size();
        if(report.at("objectBytes")!=objectBytes || report.at("modulesLoaded")!=loaded ||
           requests<loaded || requests-loaded!=report.at("moduleReuses") ||
           report.at("bmiBytes")!=bytes_total ||
           report.at("importedFunctions")!=records_total || report.at("typedBindings")!=records_total)return {};
        if(batched) {
            for(const char* key:{"bmiRecordsBound","bmiReads","bmiBytesRead","batchBmiReuses"})
                if(!report.at(key).is_number_unsigned())return {};
            if(report.at("bmiRecordsRead")!=0 || report.at("bmiReads")!=0 || report.at("bmiBytesRead")!=0 ||
               report.at("bmiRecordsBound")!=records_total || report.at("batchBmiReuses")!=loaded)return {};
        }else if(report.at("bmiRecordsRead")!=records_total)return {};
        const auto& modules=report.at("modules");
        if(!modules.is_array() || modules.size()!=loaded)return {};
        std::set<string> observed;
        for(const auto& m:modules) {
            const auto name=m.at("name").get<string>();
            if(!expected.contains(name) || !observed.insert(name).second)return {};
            const auto& provider=*expected.at(name);
            if(m.at("bmi")!=provider.at("bmi") ||
               !m.at("cxxEdition").is_number_unsigned() || !m.at("exportedFunctions").is_number_unsigned() ||
               !m.at("bmiBytes").is_number_unsigned() || m.at("cxxEdition")!=edition ||
               m.at("exportedFunctions")!=provider.at("exportedFunctions") ||
               m.at("bmiBytes")!=provider.at("bmiBytes"))return {};
        }
        const auto& symbols=report.at("importedSymbols");
        if(!symbols.is_array() || symbols.size()>report.at("importedCalls") ||
           (symbols.empty() && report.at("importedCalls")!=0))return {};
        for(const auto& symbol:symbols)
            if(!symbol.is_string() || !offered.contains(symbol.get_ref<const string&>()) ||
               !selected.insert(symbol.get<string>()).second)return {};
        return report;
    }catch(const Json::exception&){return {};}
}
inline std::optional<Json> native_module_importer_report(std::string_view bytes,
    const Json& provider,int edition,const Path& source,const Path& object,std::uintmax_t objectBytes) {
    return native_module_importer_report(bytes,std::vector<Json>{provider},edition,source,object,objectBytes);
}
}
