// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "native_sources.hpp"
#include "native_cxc_profile.hpp"
#include "native_runtime_obligation.hpp"

namespace cx {
inline bool native_ownership_capability(const Json& info) {
    try {return info.at("backend")=="native" &&
                info.at("ownershipSummaryScope")=="native-interprocedural-ownership-v1";}
    catch(const Json::exception&){return false;}
}
struct NativeStrictProgram { Strings sources; string output,app; int edition; };
inline NativeStrictProgram native_strict_program(const Plan& plan,const Options& opt) {
    if(opt.execution_mode!="strict-program" || (opt.command!="build" && opt.command!="run") ||
       plan.roots.size()!=1 || plan.nodes.size()!=1 || opt.typed_facts || opt.diagnostic_facts ||
       opt.compile_facts || opt.analyzer_collect_semantic || !opt.entry.empty())
        fail("ownership","strict-program requires one local app and its grouped ownership proof");
    const auto& app=plan.nodes.at(plan.roots.front());
    if(app.is_host || !app.registry.is_null() || !app.deps.empty() || !app.tools.empty() ||
       !app.dev_deps.empty() || !app.private_deps.empty() || !app.cfg.contains("native"))
        fail("ownership","strict-program cannot consume external providers or host tools");
    const auto& model=app.cfg.at("native");
    if(model.value("kind",string{})!="app" || model.value("modules",false) || app.cfg.contains("exports"))
        fail("ownership","strict-program needs a non-module Native app");
    const bool obligations=native_runtime_obligation_requested(plan);
    if(obligations&&(model.value("sdkComponent",string{})!="freestanding-runtime"||
        model.value("runtimeObligations",string{})!=native_runtime_obligation_scope||
        plan.target.id!="linux-x64"||!opt.offline||opt.release||
        (!opt.compile_device.empty()&&opt.compile_device!="cpu")))
        fail("ownership","runtime obligations require explicit matching freestanding-runtime, local CPU offline dev application");
    static const std::set<string> allowed={"kind","output","outputDev","outputRelease",
                                          "modules","sources","sourcesRelease"};
    for(const auto& [key,value]:model.items())if(!allowed.contains(key)&&!(obligations&&(key=="sdkComponent"||key=="runtimeObligations")))
        fail("ownership","unsupported strict-program native."+key);
    const auto sources=native_sources(model,opt.release).get<Strings>();
    std::set<string> unique;
    if(obligations?sources.size()!=1:(sources.size()<2||sources.size()>32))
        fail("ownership",obligations?"runtime obligations require exactly one source":"strict-program requires 2–32 ordered C++ sources");
    for(const auto& source:sources){
        const auto ext=Path(source).extension();
        if((ext!=".cpp" && ext!=".cc" && ext!=".cxx") || !unique.insert(source).second)
            fail("ownership","strict-program requires distinct ordinary C++ sources");
    }
    const auto output=model.value(opt.release?"outputRelease":"outputDev",model.value("output",string("application")));
    if(output.empty() || Path(output).filename()!=Path(output) || output=="." || output==".." ||
       output=="combined.o" || output=="ownership.json" || output=="combined.o.native-safety.jsonl" ||
       output.ends_with(".pending") ||
       (obligations&&(output=="source.obj"||output=="typed.json"||
        output=="dependencies.json"||output=="provisional.json"||output=="runtime-closure.json")))
        fail("ownership","strict-program requires a distinct local application output name");
    const int edition=app.cfg.at("cpp").get<int>();
    if(!native_supported_edition(edition))fail("ownership","unsupported strict-program C++ edition");
    return {sources,output,app.id,edition};
}

inline std::optional<Json> native_ownership_report(std::string_view bytes,const Strings& sources,
    int edition,const Path& object,std::uintmax_t objectBytes,const Json& safety) {
    if(bytes.empty() || bytes.size()>1024*1024 || objectBytes==0 || sources.size()<2 || sources.size()>32)return {};
    bool duplicate=false;
    std::vector<std::set<string>> members;
    auto callback=[&](int,Json::parse_event_t event,Json& value) {
        switch(event){
        case Json::parse_event_t::object_start:members.emplace_back();break;
        case Json::parse_event_t::key:if(!members.back().insert(value.get<string>()).second)duplicate=true;break;
        case Json::parse_event_t::object_end:members.pop_back();break;
        default:break;
        }
        return true;
    };
    auto report=Json::parse(bytes,callback,false);
    if(duplicate || !report.is_object())return {};
    try {
        if(report.at("schema")!="cxc.native-ownership-facts.v1" ||
           report.at("scope")!="native-interprocedural-ownership-v1" || report.at("accepted")!=true ||
           report.at("target")!="linux-x64" || report.at("bodySafety")!="proved-closed-source" ||
           report.at("sources")!=sources || report.at("object")!=object.generic_string() ||
           !report.at("cxxEdition").is_number_unsigned() || report.at("cxxEdition")!=edition ||
           !report.at("objectBytes").is_number_unsigned() || report.at("objectBytes")!=objectBytes ||
           safety.at("policy").at("cxxEdition")!=edition || safety.at("summary").at("accepted")!=true ||
           safety.at("summary").at("objectBytes")!=objectBytes)return {};
        const auto& work=report.at("work");
        for(const auto* key:{"translationUnits","functions","edges","crossUnitEdges","summaryBuilds",
                             "summaryReuses","borrowParameterChecks","borrowArgumentChecks",
                             "borrowForwardChecks","borrowReadChecks"})
            if(!work.at(key).is_number_unsigned())return {};
        const auto& functions=report.at("functions");
        const auto& edges=report.at("edges");
        const auto& strict=safety.at("summary");
        if(work.at("translationUnits")!=sources.size() || !functions.is_array() || !edges.is_array() ||
           functions.empty() || work.at("functions")!=functions.size() || work.at("edges")!=edges.size() ||
           work.at("summaryBuilds")!=work.at("functions") || work.at("summaryReuses")!=work.at("edges") ||
           strict.at("functions")!=work.at("functions") ||
           strict.at("sourceFunctionsChecked")!=work.at("functions") || strict.at("constantOnlyFunctions")!=0)return {};
        std::map<std::uint64_t,std::uint64_t> units;
        for(const auto& fn:functions){
            if(!fn.at("symbolId").is_number_unsigned() || !fn.at("unitIndex").is_number_unsigned() ||
               fn.at("unitIndex")>=sources.size() || !fn.at("name").is_string() || fn.at("name")=="" ||
               !fn.at("result").is_number_unsigned() || fn.at("result")>3 ||
               !fn.at("parameters").is_array() || !fn.at("noexcept").is_boolean() ||
               !units.emplace(fn.at("symbolId").get<std::uint64_t>(),fn.at("unitIndex").get<std::uint64_t>()).second)
                return {};
            for(const auto& parameter:fn.at("parameters"))
                if(!parameter.is_number_unsigned() || parameter==0 || parameter==4 || parameter>7)return {};
        }
        std::uint64_t cross=0;
        std::map<std::uint64_t,std::set<std::uint64_t>> callers;
        std::map<std::uint64_t,std::size_t> pending;
        for(const auto& [id,unit]:units)pending.emplace(id,0);
        for(const auto& edge:edges){
            if(!edge.at("caller").is_number_unsigned() || !edge.at("callee").is_number_unsigned())return {};
            const auto caller=edge.at("caller").get<std::uint64_t>(),callee=edge.at("callee").get<std::uint64_t>();
            if(!units.contains(caller) || !units.contains(callee) || units.at(callee)>units.at(caller))return {};
            if(units.at(callee)!=units.at(caller))++cross;
            // Repeated actual calls remain counted in the producer receipt.
            // For cycle detection only, collapse identical edge endpoints.
            if(callers[callee].insert(caller).second)++pending.at(caller);
        }
        if(work.at("crossUnitEdges")!=cross)return {};
        std::vector<std::uint64_t> ready;
        for(const auto& [id,count]:pending)if(!count)ready.push_back(id);
        for(std::size_t i=0;i<ready.size();++i)
            if(const auto found=callers.find(ready[i]);found!=callers.end())
                for(const auto caller:found->second)if(--pending.at(caller)==0)ready.push_back(caller);
        if(ready.size()!=functions.size())return {};
        return report;
    }catch(const Json::exception&){return {};}
}
}
