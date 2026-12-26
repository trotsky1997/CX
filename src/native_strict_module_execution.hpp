// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_strict_module_graph.hpp"
#include "native_module_batch.hpp"
#include "native_ownership_profile.hpp"
#include "native_dag_transaction.hpp"

namespace cx {
inline bool native_strict_module_capability(const Json& sdk) {
    try{return sdk.at("capabilities").at("strictModuleProgramScope")=="native-strict-module-program-v1";}
    catch(const Json::exception&){return false;}
}
inline bool native_strict_module_requested(const Plan& plan,const Options& opt) {
    return native_strict_request(opt)&&(opt.command=="build"||opt.command=="run")&&
        (native_module_batch_requested(plan)||native_module_importer_requested(plan));
}
struct NativeStrictModuleApplication {
    NativeStrictProgram program;
    std::vector<StrictModuleUnit> units;
    Json graph;
};
inline NativeStrictModuleApplication native_strict_module_application(const Plan& plan,const Options& opt,
    StrictModuleGraphObservation&& observed) {
    auto reject=[&](const string& message) -> void {
        internal::Failure error("module",message);error.evidence["nativeModuleGraph"]=observed.proof;throw error;
    };
    if(!native_strict_module_requested(plan,opt)||!opt.offline||plan.roots.size()!=1||
       observed.units.size()<2||observed.units.size()>32||observed.units.size()!=plan.nodes.size()||
       observed.proof.at("graphValidated")!=true||opt.execution_mode!="compile"||
       opt.typed_facts||opt.diagnostic_facts||opt.compile_facts||opt.analyzer_collect_semantic||
       !opt.entry.empty()||!opt.modules.empty()||opt.cuda||opt.asan||opt.ubsan||opt.tsan||
       opt.static_runtime||opt.allow_tools||opt.deny_warnings||
       (!opt.runtime.empty()&&opt.runtime!="auto")||
       (!opt.compile_device.empty()&&opt.compile_device!="cpu"&&opt.compile_device!="auto"))
        reject("Native Strict module program admits only an offline independent scalar module application graph");
    const auto& app=plan.nodes.at(plan.roots.front());const auto& n=app.cfg.at("native");
    const auto check_node=[&](const Node& node) {
        if(node.is_host||!node.registry.is_null()||!node.tools.empty()||!node.dev_deps.empty()||
           !node.private_deps.empty()||!node.cfg.value("safety",Json::object()).empty()||
           !node.cfg.value("generate",Json::object()).empty()||node.cfg.contains("cuda")||
           node.cfg.value("toolchain",Json::object()).value("runtime",string("auto"))!="auto")
            reject("unsupported Native Strict module program package configuration "+node.id);
        const auto required=node.cfg.value("requires",Json::object());
        for(const auto& [key,value]:required.items())
            if((value.is_boolean()&&value.get<bool>())||(key=="proposals"&&!value.empty()))
                reject("unsupported Native Strict module program feature in "+node.id);
    };
    check_node(app);
    static const std::set<string> fields={"kind","output","outputDev","outputRelease","modules","sources","sourcesRelease"};
    for(const auto& [key,_]:n.items())if(!fields.contains(key))
        reject("unsupported Native Strict module program application native."+key);
    if(n.at("kind")!="app"||n.value("modules",false)!=true||app.cfg.contains("exports"))
        reject("Native Strict module program needs one named-module application");
    const auto edition=app.cfg.at("cpp").get<int>();
    const auto output=n.value(opt.release?"outputRelease":"outputDev",n.value("output",string("application")));
    if(!native_dag_leaf(output)||output=="combined.o"||output=="ownership.json"||
       output=="combined.o.native-safety.jsonl"||output=="module-program.tsv"||output.ends_with(".pending"))
        reject("Native Strict module program requires a distinct local application output");
    std::set<string> declared(app.deps.begin(),app.deps.end()),names;
    if(declared.size()+1!=plan.nodes.size()||declared.size()!=app.deps.size()||declared.contains(app.id))
        reject("Native Strict module program needs exact direct independent provider dependencies");
    NativeStrictModuleApplication result{{{},output,app.id,edition},{},observed.proof};
    std::optional<StrictModuleUnit> importer;
    for(const auto& u:observed.units) {
        if(u.package==app.id) {
            const auto ext=u.source.extension();
            if(importer||!u.scope.empty()||!u.module.empty()||
               (ext!=".cpp"&&ext!=".cc"&&ext!=".cxx"))
                reject("Native Strict module program needs one ordinary importer source");
            importer=u;
        } else {
            if(!declared.contains(u.package)||!u.imports.empty()||u.scope!="PUBLIC")
                reject("Native Strict module program provider dependencies are not independent");
            const auto& node=plan.nodes.at(u.package);check_node(node);
            auto provider=native_module_provider_node(node,opt);
            if(provider.edition!=edition||provider.name!=u.module||provider.source!=u.relative||
               !names.insert(u.module).second)
                reject("Native Strict module program actual provider identity/edition differs from selected declaration");
            result.units.push_back(u);
        }
    }
    if(!importer||names.size()!=declared.size()||
       std::set<string>(importer->imports.begin(),importer->imports.end())!=names||
       importer->imports.size()!=names.size())
        reject("Native Strict module program importer must observe exactly its selected provider set");
    result.units.push_back(std::move(*importer));
    for(const auto& u:result.units)result.program.sources.push_back(u8(u.source));
    return result;
}
inline string native_strict_module_request(const NativeStrictModuleApplication& app) {
    string request="cxc-native-strict-module-program/1\n";
    for(const auto& unit:app.units) {
        if(!unit.module.empty())
            request+="provider\t"+native_batch_field(unit.module)+"\t"+native_batch_field(u8(unit.source))+"\n";
        else request+="importer\t"+native_batch_field(u8(unit.source))+"\t"+native_batch_field(join(unit.imports,","))+"\n";
    }
    if(request.size()>256*1024)fail("module","Native Strict module program request exceeds manifest budget");
    return request;
}
// Only invoked on the successful producer's fresh ownership receipt after
// the existing complete Strict scope/physical object/ownership validator.
// Join exact source units and imported calls to the independently observed
// P1689 dependency graph. Body evidence never comes from this graph alone.
inline bool native_strict_module_report(const Json& ownership,const NativeStrictModuleApplication& app,size_t manifest_bytes) {
    try {
        const auto& group=ownership.at("moduleProgram");const auto& units=group.at("units");const auto& work=ownership.at("work");
        if(group.at("scope")!="native-strict-module-program-v1"||group.at("providerUnits")!=app.units.size()-1||
           group.at("importerUnits")!=1||group.at("interfaceReads")!=app.units.size()-1||
           group.at("manifestBytes")!=manifest_bytes||!units.is_array()||units.size()!=app.units.size())return false;
        for(const auto* key:{"providerUnits","importerUnits","manifestBytes","interfaceReads","interfaceRecords",
                "interfaceBytes","typedBindings","importedCalls","interfaceReuses"})
            if(!group.at(key).is_number_unsigned())return false;
        uint64_t records=0,bytes=0;
        std::map<string,size_t> provider_indices;
        for(size_t i=0;i<units.size();++i) {
            const auto& row=units[i];const auto& selected=app.units[i];
            if(row.at("source")!=u8(selected.source)||row.at("module")!=selected.module||
               row.at("imports")!=selected.imports)return false;
            for(const auto* key:{"interfaceRecords","interfaceBytes","typedBindings","importedCalls","interfaceReuses"})
                if(!row.at(key).is_number_unsigned())return false;
            if(i+1<units.size()) {
                if(row.at("kind")!="provider"||row.at("interfaceRecords")==0||row.at("interfaceRecords")>4096-records||
                   row.at("interfaceBytes")==0||row.at("interfaceBytes")>8*1024*1024-bytes||
                   row.at("typedBindings")!=0||row.at("importedCalls")!=0||row.at("interfaceReuses")!=0||
                   !provider_indices.emplace(selected.module,i).second)return false;
                records+=row.at("interfaceRecords").get<uint64_t>();bytes+=row.at("interfaceBytes").get<uint64_t>();
            }else if(row.at("kind")!="importer"||row.at("interfaceRecords")!=0||row.at("interfaceBytes")!=0||
                     row.at("typedBindings")!=records||row.at("importedCalls")!=group.at("importedCalls")||
                     row.at("interfaceReuses")!=selected.imports.size())return false;
        }
        if(group.at("interfaceRecords")!=records||group.at("interfaceBytes")!=bytes||group.at("typedBindings")!=records||
           group.at("interfaceReuses")!=provider_indices.size()||group.at("importedCalls")!=work.at("crossUnitEdges"))return false;
        std::map<uint64_t,size_t> by_symbol;
        for(const auto& f:ownership.at("functions"))
            if(!by_symbol.emplace(f.at("symbolId").get<uint64_t>(),f.at("unitIndex").get<size_t>()).second)return false;
        uint64_t cross=0;
        const auto importer=units.size()-1;
        for(const auto& e:ownership.at("edges")) {
            const auto caller=by_symbol.at(e.at("caller").get<uint64_t>()),callee=by_symbol.at(e.at("callee").get<uint64_t>());
            if(caller==callee)continue;
            if(caller!=importer||callee>=importer||
               !provider_indices.contains(app.units[callee].module))return false;
            ++cross;
        }
        return group.at("importedCalls")==cross;
    }catch(const Json::exception&){return false;}catch(const std::out_of_range&){return false;}
}
}
