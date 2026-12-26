// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_sdk_discovery.hpp"
#include "native_sources.hpp"
#include "native_named_graph.hpp"
#include "upstream.hpp"
#include <deque>

namespace cx {
inline constexpr size_t strict_module_units_limit=4096;
inline constexpr size_t strict_module_edges_limit=65536;
struct StrictModuleUnit {
    string package,relative,scope;
    Path source;
    string module;
    Strings imports;
};
inline bool strict_module_name(std::string_view name) {
    if(name.empty()||name.size()>256)return false;
    bool start=true,partition=false;
    for(char c:name) {
        if(c=='.'||c==':') {
            if(start||(c==':'&&partition))return false;
            partition|=c==':';start=true;continue;
        }
        bool letter=(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';
        if(!letter&&(start||c<'0'||c>'9'))return false;
        start=false;
    }
    return !start;
}
// CXC writes one rule per actual selected preprocess operation. The
// invocation-owned primary output is the binding, not a user's sidecar.
inline bool strict_module_rule(std::string_view bytes,const string& output,StrictModuleUnit& unit) {
    if(bytes.empty()||bytes.size()>256*1024)return false;
    bool duplicate=false;
    std::vector<std::set<string>> keys;
    auto cb=[&](int,Json::parse_event_t event,Json& v) {
        if(event==Json::parse_event_t::object_start)keys.emplace_back();
        if(event==Json::parse_event_t::key&&!keys.back().insert(v.get<string>()).second)duplicate=true;
        if(event==Json::parse_event_t::object_end)keys.pop_back();
        return true;
    };
    auto doc=Json::parse(bytes,cb,false);
    if(duplicate||!doc.is_object())return false;
    try {
        if(doc.at("version")!=1||doc.at("revision")!=0||!doc.at("rules").is_array()||doc.at("rules").size()!=1)return false;
        const auto& rule=doc.at("rules").front();
        if(rule.at("primary-output")!=output)return false;
        string module;
        Strings imports;
        if(rule.contains("provides")) {
            const auto& providers=rule.at("provides");
            if(!providers.is_array()||providers.size()!=1||!providers.front().at("is-interface").is_boolean())return false;
            module=providers.front().at("logical-name").get<string>();
            // Non-exported partitions need the as-yet unsupported
            // Native typed partition semantics; never silently admit them.
            if(!strict_module_name(module)||providers.front().at("is-interface")!=true)return false;
        }
        if(rule.contains("requires")) {
            const auto& requires_=rule.at("requires");
            if(!requires_.is_array()||requires_.size()>strict_module_edges_limit)return false;
            std::set<string> unique;
            for(const auto& row:requires_) {
                const auto name=row.at("logical-name").get<string>();
                if(row.value("lookup-method",string("by-name"))!="by-name"||!strict_module_name(name)||!unique.insert(name).second)return false;
                imports.push_back(name);
            }
        }
        unit.module=std::move(module);unit.imports=std::move(imports);
        return true;
    }catch(const Json::exception&){return false;}
}
struct StrictModuleGraphResult {
    bool valid=false;
    string error;
    size_t providers=0,edges=0,ordered=0;
};
inline StrictModuleGraphResult strict_module_graph(const Plan& plan,const std::vector<StrictModuleUnit>& units) {
    StrictModuleGraphResult result;
    auto reject=[&](string value){result.error=std::move(value);return result;};
    if(units.empty()||units.size()>strict_module_units_limit)return reject("selected module unit budget");
    std::map<string,size_t> providers;
    std::set<Path> paths;
    std::map<string,std::set<string>> public_modules;
    for(size_t i=0;i<units.size();++i) {
        const auto& u=units[i];
        if(!plan.nodes.contains(u.package)||u.source.empty()||!paths.insert(u.source).second)
            return reject("duplicate or unselected source "+u.relative);
        if(u.module.empty()!=u.scope.empty()||
           (!u.scope.empty()&&u.scope!="PUBLIC"&&u.scope!="PRIVATE"))
            return reject("compiler interface does not match selected declaration "+u.relative);
        if(!u.module.empty()) {
            if(u.module=="std"||u.module=="cx.runtime"||!providers.emplace(u.module,i).second)
                return reject("duplicate or unavailable module provider "+u.module+" in "+u.relative);
            ++result.providers;
            if(u.scope=="PUBLIC")public_modules[u.package].insert(u.module);
        }
    }
    for(const auto& [id,node]:plan.nodes)
        for(const auto& name:node.cfg.value("exports",Strings{}))
            if(!public_modules[id].contains(name))return reject("declared public module "+name+" has no observed provider in "+id);
    std::vector<size_t> needs(units.size());
    std::vector<std::vector<size_t>> dependents(units.size());
    for(size_t i=0;i<units.size();++i) {
        const auto& u=units[i];const auto& owner=plan.nodes.at(u.package);
        for(const auto& name:u.imports) {
            if(result.edges==strict_module_edges_limit)return reject("selected module edge budget");
            ++result.edges;
            auto at=providers.find(name);
            if(at==providers.end())return reject(u.relative+" imports unobserved module "+name);
            const auto& provider=units[at->second];
            if(u.scope=="PUBLIC"&&provider.scope!="PUBLIC")
                return reject(u.relative+" public interface imports private module "+name);
            if(provider.package!=u.package) {
                if(provider.scope!="PUBLIC"||
                   std::find(owner.deps.begin(),owner.deps.end(),provider.package)==owner.deps.end())
                    return reject(u.relative+" imports "+name+" without a public direct dependency on "+provider.package);
                if(u.scope=="PUBLIC"&&std::find(owner.private_deps.begin(),owner.private_deps.end(),provider.package)!=owner.private_deps.end())
                    return reject(u.relative+" public interface imports implementation-only dependency "+provider.package);
            }
            ++needs[i];dependents[at->second].push_back(i);
        }
    }
    std::deque<size_t> ready;
    for(size_t i=0;i<needs.size();++i)if(!needs[i])ready.push_back(i);
    while(!ready.empty()) {
        auto i=ready.front();ready.pop_front();++result.ordered;
        for(auto x:dependents[i])if(--needs[x]==0)ready.push_back(x);
    }
    if(result.ordered!=units.size())return reject("cycle in actual selected module dependency graph");
    result.valid=true;return result;
}
inline std::vector<StrictModuleUnit> strict_module_inventory(const Plan& plan,const Options& opt) {
    std::vector<StrictModuleUnit> units;
    std::set<Path> paths;
    std::set<string> members;
    if(plan.target.id!="linux-x64"||!opt.offline||!plan.issues.empty()||plan.nodes.size()>256||
       plan.order.size()!=plan.nodes.size())fail("module","Strict Native module graph needs a closed offline local target");
    for(const auto& id:plan.order) {
        if(!plan.nodes.contains(id)||!members.insert(id).second)fail("module","invalid selected module package order");
        const auto& node=plan.nodes.at(id);
        if(node.is_host||!node.registry.is_null()||!node.tools.empty()||!node.dev_deps.empty()||!node.cfg.contains("native"))
            fail("module","Strict Native module graph cannot scan host, external, generated or development package "+id);
        const auto& n=node.cfg.at("native");
        if(native_generators(n,opt.release)||n.contains("generateHeader")||!node.cfg.value("generate",Json::object()).empty())
            fail("module","Strict Native module graph cannot scan generated inputs in "+id);
        auto edition=node.cfg.at("cpp").get<int>();
        if(!native_supported_edition(edition)||edition<20)fail("module","unsupported module edition in "+id);
        const auto scopes=n.value("moduleInterfaces",Json::object());
        std::set<string> selected;
        for(const auto& relative:native_sources(n,opt.release).get<Strings>()) {
            if(units.size()==strict_module_units_limit||!selected.insert(relative).second)
                fail("module","duplicate or excessive selected source "+relative);
            auto source=local(plan.root,relative,"selected module source");
            const auto ext=source.extension();
            if((ext!=".cpp"&&ext!=".cc"&&ext!=".cxx"&&ext!=".cppm"&&ext!=".ixx"&&ext!=".mpp")||
               !fs::is_regular_file(source)||!paths.insert(source).second)
                fail("module","unsupported or duplicate selected module source "+relative);
            string scope;
            if(scopes.contains(relative))scope=scopes.at(relative).get<string>();
            if(!scope.empty()&&scope!="PUBLIC"&&scope!="PRIVATE")fail("module","invalid module interface scope "+relative);
            units.push_back({id,relative,scope,source,{},{}});
        }
        for(const auto& [file,_]:scopes.items())if(!selected.contains(file))
            fail("module","module interface is not a selected source "+file);
    }
    return units;
}
inline void strict_module_options(Strings& args,const Json& options,const Path& root) {
    for(const auto& flag:options.value("flags",Strings{})){validate_native_option(flag,false);args.push_back(flag);}
    for(const auto& def:options.value("defines",Strings{})) {
        if(def.empty()||def.find_first_of("\r\n")!=string::npos||def.find(char(0))!=string::npos)
            fail("module","invalid selected module macro");
        args.push_back("-D"+def);
    }
    for(const auto* type:{"includes","systemIncludes"})
        for(const auto& name:options.value(type,Strings{})) {
            const auto dir=name=="."?root:local(root,name,"module include");
            if(!fs::is_directory(dir))fail("module","missing selected include directory "+name);
            args.insert(args.end(),{string(type)=="includes"?"-I":"-isystem",u8(dir)});
        }
}
// This is a real dependency preflight, not a safety receipt. It is invoked
// before any Strict module compile/link. A complete graph alone
// cannot authorize imported body safety; the selected producer must prove it.
struct StrictModuleGraphObservation {
    std::vector<StrictModuleUnit> units;
    Json proof;
};
inline StrictModuleGraphObservation strict_module_graph_preflight(const Plan& plan,const Compiler& cc,const Options& opt) {
    auto units=strict_module_inventory(plan,opt);
    Json proof={{"schema","cx-native-strict-module-graph/1"},{"producer",u8(cc.exe)},
        {"target",plan.target.id},{"plannedUnits",units.size()},{"scannedUnits",0},
        {"scanAttempts",0},{"graphValidated",false},{"bodySafety","unproved"},
        {"accepted",false},{"units",Json::array()}};
    auto reject=[&](const string& message) {
        internal::Failure e("module",message);e.evidence["nativeModuleGraph"]=proof;throw e;
    };
    Temp temporary;
    size_t bytes_total=0;
    for(size_t i=0;i<units.size();++i) {
        auto& u=units[i];const auto& node=plan.nodes.at(u.package);const auto& native=node.cfg.at("native");
        Strings args={"--backend=native","--target=linux","--compile-device=cpu",
            string("-std=")+(native.value("gnu",false)?"gnu++":"c++")+node.cfg.at("cpp").dump(),
            "-nostdinc","-nostdinc++",native_sdk_sysroot_argument(cc.native_sdk_discovery),"-fmodules-ts"};
        language_flags(args,cc,node.cfg);
        upstream_flags(args,plan,node,false,cc.family);
        strict_module_options(args,native.value("common",Json::object()),plan.root);
        strict_module_options(args,named_native_target(native,plan.target.id).value("common",Json::object()),plan.root);
        strict_module_options(args,native.value(opt.release?"release":"dev",Json::object()),plan.root);
        for(const auto* key:{"perFile",opt.release?"perFileRelease":"perFileDev"})
            if(native.contains(key)&&native.at(key).contains(u.relative))
                strict_module_options(args,native.at(key).at(u.relative),plan.root);
        const auto name=std::to_string(i),target=name+".obj";
        const auto ddi=temporary.dir/(name+".ddi"),pp=temporary.dir/(name+".ii");
        args.insert(args.end(),{"-E","-fdeps-format=p1689r5","-fdeps-file="+u8(ddi),
                    "-fdeps-target="+target,"-x","c++",u8(u.source),"-o",u8(pp)});
        proof["scanAttempts"]=i+1;
        const auto run=run_process(cc.exe,args,temporary.dir);
        if(run.status) {
            proof["blocker"]={{"source",u8(u.source)},{"package",u.package},{"exitCode",run.status},
                {"stderr",run.err.substr(0,65536)}};
            reject("Native Strict module dependency scan failed for "+u.relative+" (exit "+std::to_string(run.status)+"): "+run.err.substr(0,4096));
        }
        if(!fs::is_regular_file(ddi)||fs::file_size(ddi)>256*1024||
           fs::file_size(ddi)>16*1024*1024-bytes_total)
            reject("Native Strict module dependency scan exceeded report budget or omitted rule for "+u.relative);
        bytes_total+=fs::file_size(ddi);
        if(!strict_module_rule(read(ddi),target,u))
            reject("Native Strict module dependency scan returned unsupported rule for "+u.relative);
        proof["scannedUnits"]=i+1;
        proof["units"].push_back({{"package",u.package},{"source",u8(u.source)},{"scope",u.scope},
            {"provides",u.module},{"requires",u.imports}});
        std::error_code ec;fs::remove(pp,ec);
        if(ec)reject("cannot retire temporary Native module preprocessed source");
        fs::remove(ddi,ec);
        if(ec)reject("cannot retire temporary Native module dependency rule");
    }
    const auto graph=strict_module_graph(plan,units);
    proof["providers"]=graph.providers;proof["dependencyEdges"]=graph.edges;
    proof["topologicallyOrderedUnits"]=graph.ordered;
    proof["graphValidated"]=graph.valid;
    if(!graph.valid)reject("Native Strict module graph rejected: "+graph.error);
    return {std::move(units),std::move(proof)};
}
[[noreturn]] inline void reject_unproved_module_graph(const StrictModuleGraphObservation& graph) {
    internal::Failure error("module","Native Strict module graph dependencies validated; imported body safety is not proved");
    error.evidence["nativeModuleGraph"]=graph.proof;throw error;
}
}
