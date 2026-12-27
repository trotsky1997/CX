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
inline bool native_strict_module_groups_capability(const Json& sdk) {
    try{return native_strict_module_chain_capability(sdk)&&sdk.at("capabilities").at("strictModuleGroupsScope")=="native-strict-module-source-groups-v1";}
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
    bool source_groups=false;
    size_t support_units=0;
};
inline NativeStrictModuleApplication native_strict_module_application(const Plan& plan,const Options& opt,
    StrictModuleGraphObservation&& observed,bool chain_capability=false,bool groups_capability=false) {
    auto reject=[&](const string& message) -> void {
        internal::Failure error("module",message);error.evidence["nativeModuleGraph"]=observed.proof;throw error;
    };
    if(!native_strict_module_requested(plan,opt)||!opt.offline||plan.roots.size()!=1||
       observed.units.size()<2||observed.units.size()>32||observed.units.size()<plan.nodes.size()||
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
    std::map<string,std::vector<size_t>> packages;
    std::map<string,NativeModuleProviderPackage> profiles;
    std::map<string,std::set<string>> observed_sources,observed_exports,observed_primaries;
    NativeStrictModuleApplication result{{{},output,app.id,edition},{},observed.proof};
    std::optional<StrictModuleUnit> importer;
    std::vector<StrictModuleUnit> providers,supports;
    for(const auto& u:observed.units) {
        if(u.package==app.id) {
            const auto ext=u.source.extension();
            if(importer||!u.scope.empty()||!u.module.empty()||
               (ext!=".cpp"&&ext!=".cc"&&ext!=".cxx"))
                reject("Native Strict module program needs one ordinary importer source");
            importer=u;
        } else {
            const auto& node=plan.nodes.at(u.package);
            auto profile=profiles.find(u.package);
            if(profile==profiles.end()) {
                check_node(node);
                profile=profiles.emplace(u.package,native_module_provider_package(node,opt,chain_capability,groups_capability,groups_capability)).first;
                if(profile->second.edition!=edition)
                    reject("Native Strict module program actual provider identity/edition differs from selected declaration");
            }
            if(!observed_sources[u.package].insert(u.relative).second||
               std::find(profile->second.sources.begin(),profile->second.sources.end(),u.relative)==profile->second.sources.end())
                reject("Native Strict module program source not in selected provider package "+u.package);
            if(u.scope.empty()&&u.module.empty()) {
                const auto ext=u.source.extension();
                if(!groups_capability)reject("selected CXCfronted cannot prove a multi-source Strict module provider");
                if(!u.imports.empty()||(ext!=".cpp"&&ext!=".cc"&&ext!=".cxx")||
                   std::find(profile->second.primaries.begin(),profile->second.primaries.end(),u.relative)!=profile->second.primaries.end())
                    reject("Strict module provider support needs an ordinary non-importing source "+u.relative);
                supports.push_back(u);continue;
            }
            if(u.scope!="PUBLIC")reject("Native Strict module program needs PUBLIC primary provider sources");
            const bool dependent=!node.deps.empty()||!u.imports.empty();
            if(dependent&&!chain_capability)reject("selected CXCfronted cannot prove a dependent Strict module provider");
            if(std::find(profile->second.exports.begin(),profile->second.exports.end(),u.module)==profile->second.exports.end()||
               std::find(profile->second.primaries.begin(),profile->second.primaries.end(),u.relative)==profile->second.primaries.end()||
               !modules.emplace(u.module,providers.size()).second||!observed_exports[u.package].insert(u.module).second||
               !observed_primaries[u.package].insert(u.relative).second)
                reject("Native Strict module program actual provider identity differs from selected public declaration");
            result.dependent|=dependent;
            packages[u.package].push_back(providers.size());
            providers.push_back(u);
        }
    }
    if(!importer||packages.size()+1!=plan.nodes.size())
        reject("Native Strict module program requires a primary module per provider package and one importer");
    size_t multi_primary_packages=0;
    for(const auto& [id,profile]:profiles) {
        if(!packages.contains(id)||
           observed_sources[id]!=std::set<string>(profile.sources.begin(),profile.sources.end())||
           observed_exports[id]!=std::set<string>(profile.exports.begin(),profile.exports.end())||
           observed_primaries[id]!=std::set<string>(profile.primaries.begin(),profile.primaries.end()))
            reject("Native Strict module program package public source/export inventory differs from actual selected providers in "+id);
        if(packages.at(id).size()>1)++multi_primary_packages;
    }
    for(const auto& u:supports)if(!packages.contains(u.package))
        reject("Strict module support source has no selected primary provider package "+u.package);
    result.source_groups=!supports.empty();result.support_units=supports.size();
    if(multi_primary_packages&&!result.source_groups)
        reject("Native Strict multi-primary provider packages require actual package-owned source-group support");
    std::map<string,std::set<string>> observed_direct_packages;
    const auto observe_imports=[&](const StrictModuleUnit& u) {
        const auto& node=plan.nodes.at(u.package);std::set<string> actual;
        for(const auto& name:u.imports) {
            const auto found=modules.find(name);
            if(found==modules.end()||!actual.insert(name).second)
                reject("Native Strict module program has an unobserved or duplicate import "+name);
            const auto& imported=providers[found->second];
            if(imported.package==u.package)continue;
            if(std::find(node.deps.begin(),node.deps.end(),imported.package)==node.deps.end())
                reject("Native Strict module program import lacks direct selected provider package "+imported.package);
            observed_direct_packages[u.package].insert(imported.package);
        }
    };
    for(const auto& u:providers)observe_imports(u);
    observe_imports(*importer);
    for(const auto& [id,node]:plan.nodes) {
        std::set<string> declared(node.deps.begin(),node.deps.end());
        if(declared.size()!=node.deps.size()||declared.contains(id))
            reject("invalid selected direct dependency set in "+id);
        for(const auto& dep:declared)if(!packages.contains(dep))
            reject("Native Strict module program dependency is not a selected provider "+dep);
        if(observed_direct_packages[id]!=declared)
            reject(id==app.id?"Native Strict module program importer must observe exactly its selected provider set":
                "Native Strict module provider "+id+" must observe exactly its selected direct provider set");
    }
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
    // The producer's v2 physical source closure orders selected plain
    // support TUs first, preserving actual inventory order.
    for(const auto& u:supports)result.units.push_back(u);
    while(!ready.empty()) {
        auto i=ready.front();ready.pop_front();
        result.units.push_back(providers[i]);
        for(const auto next:dependents[i])if(--needs[next]==0)ready.push_back(next);
    }
    if(result.units.size()!=supports.size()+providers.size())reject("cycle in selected Strict module provider program");
    result.units.push_back(std::move(*importer));
    for(const auto& u:result.units)result.program.sources.push_back(u8(u.source));
    result.graph["compileOrder"]=result.program.sources;
    result.graph["dependentProviders"]=result.dependent;
    result.graph["supportUnits"]=result.support_units;
    result.graph["providerPackages"]=packages.size();
    result.graph["multiPrimaryProviderPackages"]=multi_primary_packages;
    Json package_providers=Json::object();
    for(const auto& [id,indices]:packages) {
        package_providers[id]=Json::array();
        for(const auto i:indices)package_providers[id].push_back(providers[i].module);
    }
    result.graph["packageProviders"]=std::move(package_providers);
    return result;
}
inline string native_strict_module_request(const NativeStrictModuleApplication& app) {
    string request=app.source_groups?"cxc-native-strict-module-program/2\n":"cxc-native-strict-module-program/1\n";
    for(size_t i=0;i<app.units.size();++i) {
        const auto& unit=app.units[i];
        if(app.source_groups) {
            if(i<app.support_units)request+="support\t"+native_batch_field(unit.package)+"\t"+native_batch_field(u8(unit.source))+"\n";
            else if(!unit.module.empty())
                request+="provider\t"+native_batch_field(unit.package)+"\t"+native_batch_field(unit.module)+"\t"+
                    native_batch_field(u8(unit.source))+"\t"+(unit.imports.empty()?"-":native_batch_field(join(unit.imports,",")))+"\n";
            else request+="importer\t"+native_batch_field(unit.package)+"\t"+native_batch_field(u8(unit.source))+"\t"+
                    native_batch_field(join(unit.imports,","))+"\n";
        } else if(!unit.module.empty()) {
            request+="provider\t"+native_batch_field(unit.module)+"\t"+native_batch_field(u8(unit.source));
            if(!unit.imports.empty())request+="\t"+native_batch_field(join(unit.imports,","));
            request+="\n";
        } else request+="importer\t"+native_batch_field(u8(unit.source))+"\t"+native_batch_field(join(unit.imports,","))+"\n";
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
        if(units.size()<2||units.size()>32||app.support_units>=units.size()-1||
           (app.source_groups!=(app.support_units!=0)))return false;
        const auto provider_count=app.units.size()-1-app.support_units;
        if(group.at("scope")!="native-strict-module-program-v1"||group.at("providerUnits")!=provider_count||
           group.at("importerUnits")!=1||group.at("interfaceReads")!=provider_count||
           group.at("manifestBytes")!=manifest_bytes||!units.is_array()||units.size()!=app.units.size())return false;
        for(const auto* key:{"providerUnits","importerUnits","manifestBytes","interfaceReads","interfaceRecords",
                "interfaceBytes","typedBindings","importedCalls","interfaceReuses"})
            if(!group.at(key).is_number_unsigned())return false;
        const bool chain_fields=group.contains("chainScope")||group.contains("providerImportEdges")||group.contains("providerImportedCalls");
        if(app.dependent&&!chain_fields)return false;
        if(chain_fields&&(group.at("chainScope")!="native-strict-module-chain-v1"||
            !group.at("providerImportEdges").is_number_unsigned()||!group.at("providerImportedCalls").is_number_unsigned()))return false;
        const bool groups_fields=group.contains("groupScope")||group.contains("supportUnits")||group.contains("supportBindings")||group.contains("supportCalls");
        if(groups_fields!=app.source_groups)return false;
        if(groups_fields&&(group.at("groupScope")!="native-strict-module-source-groups-v1"||
           !group.at("supportUnits").is_number_unsigned()||group.at("supportUnits")!=app.support_units||
           !group.at("supportBindings").is_number_unsigned()||!group.at("supportCalls").is_number_unsigned()))return false;
        uint64_t records=0,bytes=0,bindings=0,calls=0,reuses=0,provider_edges=0,provider_calls=0,support_bindings=0,support_calls=0;
        std::map<string,size_t> provider_indices;
        std::vector<uint64_t> exported(units.size()),actual_cross(units.size()),reported_cross(units.size()),
            actual_support(units.size()),reported_support(units.size()),reported_bindings(units.size()),support_functions(units.size()),actual_functions(units.size());
        std::vector<std::set<size_t>> selected_imports(units.size());
        std::vector<std::set<uint64_t>> actual_support_bindings(units.size());
        for(size_t i=0;i<units.size();++i) {
            const auto& row=units[i];const auto& selected=app.units[i];
            if(row.at("source")!=u8(selected.source)||row.at("module")!=selected.module||
               row.at("imports")!=selected.imports)return false;
            for(const auto* key:{"interfaceRecords","interfaceBytes","typedBindings","importedCalls","interfaceReuses"})
                if(!row.at(key).is_number_unsigned())return false;
            const bool support=i<app.support_units,provider=!support&&i+1<units.size();
            if(app.source_groups) {
                if(row.at("package")!=selected.package)return false;
                for(const auto* field:{"supportBindings","supportCalls","supportFunctions"})if(!row.at(field).is_number_unsigned())return false;
                reported_bindings[i]=row.at("supportBindings").get<uint64_t>();
                reported_support[i]=row.at("supportCalls").get<uint64_t>();
                support_functions[i]=row.at("supportFunctions").get<uint64_t>();
                if(reported_support[i]>65536-support_calls||reported_bindings[i]>reported_support[i]||
                   (!provider&&(reported_bindings[i]||reported_support[i]))||
                   (support!=bool(support_functions[i])))return false;
                support_bindings+=reported_bindings[i];support_calls+=reported_support[i];
            }
            if(support) {
                if(row.at("kind")!="support"||!selected.module.empty()||!selected.imports.empty()||
                   row.at("interfaceRecords")!=0||row.at("interfaceBytes")!=0)return false;
            }else if(provider) {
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
           group.at("interfaceReuses")!=reuses||group.at("importedCalls")!=calls||work.at("crossUnitEdges")!=calls+support_calls||
           (chain_fields&&(group.at("providerImportEdges")!=provider_edges||group.at("providerImportedCalls")!=provider_calls))||
           (groups_fields&&(group.at("supportBindings")!=support_bindings||group.at("supportCalls")!=support_calls)))return false;
        std::map<uint64_t,size_t> by_symbol;
        for(const auto& f:ownership.at("functions")) {
            const auto unit=f.at("unitIndex").get<size_t>();
            if(unit>=units.size()||!by_symbol.emplace(f.at("symbolId").get<uint64_t>(),unit).second)return false;
            ++actual_functions[unit];
            if(unit<app.support_units) {
                if(f.at("result").get<uint64_t>()>3||!f.at("parameters").is_array())return false;
                for(const auto& tag:f.at("parameters"))if(tag.get<uint64_t>()<1||tag.get<uint64_t>()>3)return false;
            }
        }
        for(size_t i=0;i<app.support_units;++i)if(actual_functions[i]!=support_functions[i])return false;
        std::set<size_t> used_support;
        for(const auto& e:ownership.at("edges")) {
            const auto callee_symbol=e.at("callee").get<uint64_t>();
            const auto caller=by_symbol.at(e.at("caller").get<uint64_t>()),callee=by_symbol.at(callee_symbol);
            if(caller==callee)continue;
            if(callee<app.support_units) {
                if(caller<app.support_units||caller+1==units.size()||app.units[caller].package!=app.units[callee].package||
                   actual_support[caller]==65536)return false;
                ++actual_support[caller];actual_support_bindings[caller].insert(callee_symbol);used_support.insert(callee);
            } else {
                if(!selected_imports[caller].contains(callee)||actual_cross[caller]==65536)return false;
                ++actual_cross[caller];
            }
        }
        for(size_t i=0;i<units.size();++i)if(actual_support_bindings[i].size()!=reported_bindings[i])return false;
        return actual_cross==reported_cross&&actual_support==reported_support&&used_support.size()==app.support_units;
    }catch(const Json::exception&){return false;}catch(const std::out_of_range&){return false;}
}
}
