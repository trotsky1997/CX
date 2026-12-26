// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_module_importer.hpp"
#include <algorithm>
namespace cx {
inline bool native_module_batch_capability(const Json& info) {
    try{return info.value("backend",string{})=="native" &&
               info.value("moduleBatchScope",string{})=="native-module-batch-v1";}
    catch(const Json::exception&){return false;}
}
inline bool native_module_batch_requested(const Plan& plan) {
    if(plan.roots.size()!=1 || plan.nodes.size()<3)return false;
    const auto& root=plan.nodes.at(plan.roots.front());
    if(!root.cfg.contains("native"))return false;
    const auto& n=root.cfg.at("native");
    return n.value("kind",string{})=="app" && n.value("modules",false);
}
struct NativeModuleBatchApplication {
    struct Provider { string package; NativeModuleProvider unit; };
    std::vector<Provider> providers;
    string source,output,app;
    int edition=0;
};
inline NativeModuleBatchApplication native_module_batch_application(const Plan& plan,const Options& opt) {
    if(!native_module_batch_requested(plan) || plan.nodes.size()>32 ||
       (opt.command!="build" && opt.command!="run") || opt.execution_mode!="ordinary-module" ||
       !opt.offline)
        fail("module","Native module batch requires explicit ordinary-module --offline with 2-31 independent local providers");
    const auto& app=plan.nodes.at(plan.roots.front());
    const auto& n=app.cfg.at("native");
    if(app.is_host || !app.registry.is_null() || !app.tools.empty() || !app.dev_deps.empty() ||
       !app.private_deps.empty() || n.contains("moduleInterfaces") || app.cfg.contains("exports") ||
       !app.cfg.value("safety",Json::object()).empty() ||
       !app.cfg.value("generate",Json::object()).empty() || app.cfg.contains("cuda") ||
       app.cfg.value("toolchain",Json::object()).value("runtime",string("auto"))!="auto" ||
       opt.cuda || opt.asan || opt.ubsan || opt.tsan || opt.static_runtime || opt.allow_tools ||
       opt.deny_warnings || opt.compile_facts || opt.analyzer_collect_semantic || opt.typed_facts || opt.diagnostic_facts ||
       (!opt.runtime.empty() && opt.runtime!="auto") ||
       (!opt.compile_device.empty() && opt.compile_device!="cpu" && opt.compile_device!="auto"))
        fail("module","unsupported Native module batch application configuration");
    const auto required=app.cfg.value("requires",Json::object());
    for(const auto& [key,value]:required.items())
        if((value.is_boolean() && value.get<bool>()) || (key=="proposals" && !value.empty()))
            fail("module","Native module batch does not admit extra unproved feature requirements");
    static const std::set<string> allowed={"kind","output","outputDev","outputRelease","modules","sources","sourcesRelease"};
    for(const auto& [key,value]:n.items())
        if(!allowed.contains(key))fail("module","unsupported Native batch importer native."+key);
    const auto sources=native_sources(n,opt.release).get<Strings>();
    if(sources.size()!=1 || (Path(sources.front()).extension()!=".cpp" &&
       Path(sources.front()).extension()!=".cc" && Path(sources.front()).extension()!=".cxx"))
        fail("module","Native batch importer needs exactly one ordinary C++ source");
    const auto output=n.value(opt.release?"outputRelease":"outputDev",n.value("output",string("application")));
    if(output.empty() || Path(output).filename()!=Path(output) || output=="." || output=="..")
        fail("module","Native batch importer requires a single local application output name");
    NativeModuleBatchApplication application{{},sources.front(),output,app.id,app.cfg.at("cpp").get<int>()};
    const std::set<string> selected(app.deps.begin(),app.deps.end());
    if(selected.size()+1!=plan.nodes.size() || selected.size()!=app.deps.size() || selected.contains(app.id))
        fail("module","Native module batch requires exact declared independent provider dependencies");
    std::set<string> names,source_paths{application.source};
    for(const auto& id:plan.order) {
        if(id==app.id)continue;
        if(!selected.contains(id))fail("module","unselected Native module batch provider");
        const auto& node=plan.nodes.at(id);
        if(!node.cfg.value("safety",Json::object()).empty() || !node.cfg.value("generate",Json::object()).empty() || node.cfg.contains("cuda"))
            fail("module","Native module batch provider cannot override the current safety/body rules");
        const auto requirements=node.cfg.value("requires",Json::object());
        for(const auto& [key,value]:requirements.items())
            if((value.is_boolean()&&value.get<bool>()) || (key=="proposals"&&!value.empty()))
                fail("module","Native module batch provider does not admit extra feature requirements");
        auto provider=native_module_provider_node(node,opt);
        if(provider.edition!=application.edition || !names.insert(provider.name).second ||
           !source_paths.insert(provider.source).second)
            fail("module","Native module batch requires distinct module/source identities and one C++ edition");
        application.providers.push_back({id,std::move(provider)});
    }
    if(application.providers.size()!=selected.size())
        fail("module","Native module batch is missing a declared provider");
    return application;
}
// Input fields are emitted from the selected typed manifest graph, not
// detected by source-text matching. TSV cannot carry ambiguous delimiters.
inline string native_batch_field(std::string_view value) {
    if(value.empty() || value.find_first_of("\t\r\n")!=std::string_view::npos ||
       value.find('\0')!=std::string_view::npos)
        fail("module","invalid Native batch field");
    return string(value);
}
struct NativeBatchProviderPaths {
    string package,module;
    Path source,object,bmi,facts,safety;
};
struct NativeBatchImporterPaths {
    Path source,object,facts;
    Strings imports;
};
inline string native_module_batch_request(const std::vector<NativeBatchProviderPaths>& providers,
                                          const NativeBatchImporterPaths& importer) {
    string request="cxc-native-module-batch/1\n";
    for(const auto& p:providers) {
        if(p.module.find(',')!=string::npos)fail("module","invalid Native batch module identity");
        request+=join({native_batch_field("provider"),native_batch_field(p.module),native_batch_field(u8(p.source)),
                       native_batch_field(u8(p.object)),native_batch_field(u8(p.bmi)),
                       native_batch_field(u8(p.facts)),native_batch_field(u8(p.safety))},"\t")+"\n";
    }
    request+=join({native_batch_field("importer"),native_batch_field(u8(importer.source)),native_batch_field(u8(importer.object)),
                  native_batch_field(u8(importer.facts)),native_batch_field(join(importer.imports,","))},"\t")+"\n";
    if(request.size()>1024*1024)fail("module","Native module batch exceeds request budget");
    return request;
}
inline std::optional<Json> native_module_batch_report(std::string_view bytes,int edition,
    const std::vector<NativeBatchProviderPaths>& paths,const NativeBatchImporterPaths& importer,
    const std::vector<Json>& providers,const Json& imported) {
    if(bytes.empty() || bytes.size()>4*1024*1024 || paths.empty() || paths.size()!=providers.size() || paths.size()>31)return {};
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
    auto batch=Json::parse(bytes,callback,false);
    if(duplicate || !batch.is_object())return {};
    try {
        if(batch.at("schema")!="cxc.native-module-batch.v1" || batch.at("scope")!="native-module-batch-v1" ||
           batch.at("accepted")!=true || batch.at("target")!="linux-x64" ||
           batch.at("safety")!="ordinary-native" || batch.at("bodySafety")!="unproved" ||
           batch.at("validatedBmis")!=true || batch.at("validatedObjects")!=true ||
           !batch.at("cxxEdition").is_number_unsigned() || batch.at("cxxEdition")!=edition)return {};
        for(const char* key:{"providerUnits","importerUnits","unitsCompiled","bmiWrites","bmiWriteRecords",
                "bmiBytesWritten","bmiReads","bmiReadRecords","bmiBytesRead","bmiReuses","importRequests",
                "moduleReuses","typedBindings","importedCalls","objectBytes"})
            if(!batch.at(key).is_number_unsigned())return {};
        if(batch.at("providerUnits")!=paths.size() || batch.at("importerUnits")!=1 ||
           batch.at("unitsCompiled")!=paths.size()+1 || batch.at("bmiWrites")!=paths.size() ||
           batch.at("bmiReads")!=paths.size())return {};
        const auto& rows=batch.at("units");
        if(!rows.is_array() || rows.size()!=paths.size()+1)return {};
        std::uint64_t records=0,bmiBytes=0,objBytes=0;
        auto unit=[&](const Json& row,const Path& source,const Path& object,const Path& facts,const Json& proof) {
            return row.at("source")==u8(source) && row.at("object")==u8(object) && row.at("facts")==u8(facts) &&
                row.at("objectBytes").is_number_unsigned() && row.at("objectBytes")==proof.at("objectBytes");
        };
        for(std::size_t i=0;i<paths.size();++i) {
            const auto& p=paths[i];const auto& proof=providers[i];const auto& row=rows[i];
            if(row.at("kind")!="provider" || row.at("module")!=p.module ||
               !unit(row,p.source,p.object,p.facts,proof) || row.at("bmi")!=u8(p.bmi) ||
               row.at("safetyReport")!=u8(p.safety) || !row.at("bmiBytes").is_number_unsigned() ||
               !row.at("exportedFunctions").is_number_unsigned() ||
               row.at("bmiBytes")!=proof.at("bmiBytes") || row.at("exportedFunctions")!=proof.at("exportedFunctions"))
                return {};
            records+=row.at("exportedFunctions").get<std::uint64_t>();
            bmiBytes+=row.at("bmiBytes").get<std::uint64_t>();
            objBytes+=row.at("objectBytes").get<std::uint64_t>();
        }
        const auto& row=rows.back();
        if(row.at("kind")!="importer" || row.at("imports")!=importer.imports ||
           !unit(row,importer.source,importer.object,importer.facts,imported))return {};
        for(const char* key:{"importRequests","typedBindings","importedCalls"})
            if(!row.at(key).is_number_unsigned() || row.at(key)!=imported.at(key) || batch.at(key)!=imported.at(key))return {};
        if(!row.at("bmiReuses").is_number_unsigned() || row.at("bmiReuses")!=imported.at("batchBmiReuses") ||
           batch.at("bmiReuses")!=imported.at("batchBmiReuses") || batch.at("moduleReuses")!=imported.at("moduleReuses"))return {};
        objBytes+=row.at("objectBytes").get<std::uint64_t>();
        if(batch.at("bmiWriteRecords")!=records || batch.at("bmiReadRecords")!=records ||
           batch.at("bmiBytesWritten")!=bmiBytes || batch.at("bmiBytesRead")!=bmiBytes ||
           batch.at("objectBytes")!=objBytes)return {};
        return batch;
    }catch(const Json::exception&){return {};}
}
// Typed exported records are the actual public interface. Source location,
// private body, BMI material path and private declaration count do not
// alter these admitted C-linkage scalar signatures.
inline Json native_module_public_interface(const Json& provider) {
    Json records=Json::array();
    for(const auto& row:provider.at("exportRecords")) {
        Json record=Json::object();
        for(const char* field:{"name","symbol","returnType","parameterTypes","linkage","attachment","noexcept"})
            record[field]=row.at(field);
        records.push_back(std::move(record));
    }
    std::sort(records.begin(),records.end(),[](const auto& a,const auto& b){return a.at("symbol")<b.at("symbol");});
    return {{"module",provider.at("module")},{"target",provider.at("target")},
        {"cxxEdition",provider.at("cxxEdition")},{"exportRecords",records}};
}
inline Path native_batch_expected_raw(const Path& physical) {
    const auto generation=physical.parent_path().filename().string();
    if(generation.starts_with(".pending-"))return physical;
    return physical.parent_path().parent_path()/(".pending-"+generation)/physical.filename();
}
} // namespace cx
