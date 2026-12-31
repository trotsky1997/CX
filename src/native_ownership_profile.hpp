// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "native_sources.hpp"
#include "native_cxc_profile.hpp"
#include "native_runtime_obligation.hpp"
#include "native_ownership_summary_contract.hpp"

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
        struct Reader {
            using Node=const Json*;
            bool object(Node n)const{return n&&n->is_object();}
            bool array(Node n)const{return n&&n->is_array();}
            std::size_t size(Node n)const{return n?n->size():0;}
            Node field(Node n,const char* key)const{
                if(!object(n))return nullptr;
                const auto i=n->find(key);return i==n->end()?nullptr:&*i;
            }
            Node child(Node n,std::size_t i)const{return array(n)&&i<n->size()?&n->at(i):nullptr;}
            bool text_is(Node n,std::string_view expected)const{
                if(!n||!n->is_string())return false;
                const auto& value=n->get_ref<const string&>();
                return std::string_view(value.data(),value.size())==expected;
            }
            bool nonempty(Node n)const{return n&&n->is_string()&&!n->get_ref<const string&>().empty();}
            bool unsigned_integer(Node n,std::uint64_t& value)const{
                if(!n||!n->is_number_unsigned())return false;value=n->get<std::uint64_t>();return true;
            }
            bool boolean(Node n,bool& value)const{
                if(!n||!n->is_boolean())return false;value=n->get<bool>();return true;
            }
        };
        const Reader reader;
        const auto output=object.generic_string();
        if(!detail::native_ownership_summary_contract(reader,&report,reader,&safety,sources,edition,
            std::string_view(output.data(),output.size()),objectBytes))return {};
        return report;
    }catch(const Json::exception&){return {};}
}
}
