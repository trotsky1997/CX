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
inline bool native_strict_module_chain_capability(const Json& sdk) {
    try{return native_strict_module_capability(sdk)&&sdk.at("capabilities").at("strictModuleChainScope")=="native-strict-module-chain-v1";}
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
    bool dependent=false;
};
inline NativeStrictModuleApplication native_strict_module_application(const Plan& plan,const Options& opt,
    StrictModuleGraphObservation&& observed,bool chain_capability=false) {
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
        reject("Native Strict module program admits only an offline scalar module application graph");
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
    std::map<string,size_t> modules;
    std::map<string,size_t> packages;
    NativeStrictModuleApplication result{{{},output,app.id,edition},{},observed.proof};
    std::optional<StrictModuleUnit> importer;
    std::vector<StrictModuleUnit> providers;
    for(const auto& u:observed.units) {
        if(u.package==app.id) {
            const auto ext=u.source.extension();
            if(importer||!u.scope.empty()||!u.module.empty()||
               (ext!=".cpp"&&ext!=".cc"&&ext!=".cxx"))
                reject("Native Strict module program needs one ordinary importer source");
            importer=u;
        } else {
            if(u.scope!="PUBLIC")reject("Native Strict module program needs PUBLIC primary provider sources");
            const auto& node=plan.nodes.at(u.package);check_node(node);
            const bool dependent=!node.deps.empty()||!u.imports.empty();
            if(dependent&&!chain_capability)reject("selected CXCfronted cannot prove a dependent Strict module provider");
            auto provider=native_module_provider_node(node,opt,dependent);
            if(provider.edition!=edition||provider.name!=u.module||provider.source!=u.relative||
               !modules.emplace(u.module,providers.size()).second||!packages.emplace(u.package,providers.size()).second)
                reject("Native Strict module program actual provider identity/edition differs from selected declaration");
            result.dependent|=dependent;
            providers.push_back(u);
        }
    }
    if(!importer||providers.size()+1!=plan.nodes.size())
        reject("Native Strict module program requires exactly one selected source per package");
    const auto check_imports=[&](const StrictModuleUnit& u) {
        const auto& node=plan.nodes.at(u.package);
        std::set<string> declared(node.deps.begin(),node.deps.end()),expected;
        if(declared.size()!=node.deps.size()||declared.contains(u.package))
            reject("invalid selected direct dependency set in "+u.package);
        for(const auto& dep:declared) {
            const auto found=packages.find(dep);
            if(found==packages.end())reject("Native Strict module program dependency is not a selected provider "+dep);
            expected.insert(providers[found->second].module);
        }
        if(std::set<string>(u.imports.begin(),u.imports.end())!=expected||u.imports.size()!=expected.size())
            reject(u.package==app.id?"Native Strict module program importer must observe exactly its selected provider set":
                "Native Strict module provider "+u.package+" must observe exactly its selected direct provider set");
    };
    for(const auto& u:providers)check_imports(u);
    check_imports(*importer);
    // Require every selected provider in the actual import closure of the
    // single application, then bind the exact stable producer DAG order.
    std::set<size_t> reachable;
    std::vector<size_t> pending;
    for(const auto& name:importer->imports)if(reachable.insert(modules.at(name)).second)pending.push_back(modules.at(name));
    for(size_t i=0;i<pending.size();++i)
        for(const auto& name:providers[pending[i]].imports)
            if(reachable.insert(modules.at(name)).second)pending.push_back(modules.at(name));
    if(reachable.size()!=providers.size())reject("Native Strict module program has an unused provider outside the application import closure");
    std::vector<size_t> needs(providers.size());
    std::vector<std::vector<size_t>> dependents(providers.size());
    for(size_t i=0;i<providers.size();++i)for(const auto& name:providers[i].imports) {
        ++needs[i];dependents.at(modules.at(name)).push_back(i);
    }
    std::deque<size_t> ready;
    for(size_t i=0;i<needs.size();++i)if(!needs[i])ready.push_back(i);
    while(!ready.empty()) {
        auto i=ready.front();ready.pop_front();
        result.units.push_back(providers[i]);
        for(const auto next:dependents[i])if(--needs[next]==0)ready.push_back(next);
    }
    if(result.units.size()!=providers.size())reject("cycle in selected Strict module provider program");
    result.units.push_back(std::move(*importer));
    for(const auto& u:result.units)result.program.sources.push_back(u8(u.source));
    result.graph["compileOrder"]=result.program.sources;
    result.graph["dependentProviders"]=result.dependent;
    return result;
}
inline string native_strict_module_request(const NativeStrictModuleApplication& app) {
    string request="cxc-native-strict-module-program/1\n";
    for(const auto& unit:app.units) {
        if(!unit.module.empty()) {
            request+="provider\t"+native_batch_field(unit.module)+"\t"+native_batch_field(u8(unit.source));
            if(!unit.imports.empty())request+="\t"+native_batch_field(join(unit.imports,","));
            request+="\n";
        }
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
        if(units.size()<2||units.size()>32)return false;
        const bool chain_fields=group.contains("chainScope")||group.contains("providerImportEdges")||group.contains("providerImportedCalls");
        if(app.dependent&&!chain_fields)return false;
        if(chain_fields&&(group.at("chainScope")!="native-strict-module-chain-v1"||
            !group.at("providerImportEdges").is_number_unsigned()||!group.at("providerImportedCalls").is_number_unsigned()))return false;
        uint64_t records=0,bytes=0,bindings=0,calls=0,reuses=0,provider_edges=0,provider_calls=0;
        std::map<string,size_t> provider_indices;
        std::vector<uint64_t> exported(units.size()),actual_cross(units.size()),reported_cross(units.size());
        std::vector<std::set<size_t>> selected_imports(units.size());
        for(size_t i=0;i<units.size();++i) {
            const auto& row=units[i];const auto& selected=app.units[i];
            if(row.at("source")!=u8(selected.source)||row.at("module")!=selected.module||
               row.at("imports")!=selected.imports)return false;
            for(const auto* key:{"interfaceRecords","interfaceBytes","typedBindings","importedCalls","interfaceReuses"})
                if(!row.at(key).is_number_unsigned())return false;
            const bool provider=i+1<units.size();
            if(provider) {
                if(row.at("kind")!="provider"||row.at("interfaceRecords")==0||row.at("interfaceRecords")>4096-records||
                   row.at("interfaceBytes")==0||row.at("interfaceBytes")>8*1024*1024-bytes||
                   !provider_indices.emplace(selected.module,i).second)return false;
                exported[i]=row.at("interfaceRecords").get<uint64_t>();
                records+=exported[i];bytes+=row.at("interfaceBytes").get<uint64_t>();
            }else if(row.at("kind")!="importer"||row.at("interfaceRecords")!=0||row.at("interfaceBytes")!=0)return false;
            uint64_t expected_bindings=0;
            for(const auto& name:selected.imports) {
                const auto it=provider_indices.find(name);
                if(it==provider_indices.end()||it->second>=i||!selected_imports[i].insert(it->second).second)return false;
                expected_bindings+=exported[it->second];
            }
            const auto count=row.at("importedCalls").get<uint64_t>();
            if(row.at("typedBindings")!=expected_bindings||row.at("interfaceReuses")!=selected_imports[i].size()||
               count>65536-calls||(selected_imports[i].empty()&&count!=0))return false;
            if(provider&&!app.dependent&&!selected_imports[i].empty())return false;
            reported_cross[i]=count;bindings+=expected_bindings;calls+=count;reuses+=selected_imports[i].size();
            if(provider){provider_edges+=selected_imports[i].size();provider_calls+=count;}
        }
        if(group.at("interfaceRecords")!=records||group.at("interfaceBytes")!=bytes||group.at("typedBindings")!=bindings||
           group.at("interfaceReuses")!=reuses||group.at("importedCalls")!=calls||work.at("crossUnitEdges")!=calls||
           (chain_fields&&(group.at("providerImportEdges")!=provider_edges||group.at("providerImportedCalls")!=provider_calls)))return false;
        std::map<uint64_t,size_t> by_symbol;
        for(const auto& f:ownership.at("functions")) {
            const auto unit=f.at("unitIndex").get<size_t>();
            if(unit>=units.size()||!by_symbol.emplace(f.at("symbolId").get<uint64_t>(),unit).second)return false;
        }
        for(const auto& e:ownership.at("edges")) {
            const auto caller=by_symbol.at(e.at("caller").get<uint64_t>()),callee=by_symbol.at(e.at("callee").get<uint64_t>());
            if(caller==callee)continue;
            if(!selected_imports[caller].contains(callee)||actual_cross[caller]==65536)return false;
            ++actual_cross[caller];
        }
        return actual_cross==reported_cross;
    }catch(const Json::exception&){return false;}catch(const std::out_of_range&){return false;}
}
}
