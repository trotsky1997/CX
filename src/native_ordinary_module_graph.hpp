// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_ordinary_modules.hpp"
#include "native_package_dag.hpp"
#include <algorithm>

namespace cx {

struct NativeOrdinaryModuleUnit {
    string relative,module,scope;
    std::vector<NativeOrdinaryImport> imports;
    Json scan;
};
using NativeOrdinaryModuleGraph=std::map<string,std::vector<NativeOrdinaryModuleUnit>>;

namespace ordinary_module_detail {

// This only selects extra compiler work. It never adds an import, infers a
// module name, or makes declarations visible. Outside this path CXC rejects
// an unbound module introduction, including one introduced by a macro.
inline bool scan_candidate(const Path& source) {
    if(source.extension()==".cppm")return true;
    if(source.extension()==".cpp2")return false;
    const auto bytes=read(source);
    for(auto i=bytes.find("import");i!=string::npos;i=bytes.find("import",i+6)) {
        if(i+6==bytes.size())break;
        const auto next=bytes[i+6];
        if(next!=' ' && next!='\t' && next!='\r' && next!='\n' && next!='/' &&
           next!='\\' && next!=':' && next!='<' && next!='"')continue;
        auto p=i;
        while(p && (bytes[p-1]==' '||bytes[p-1]=='\t'||bytes[p-1]=='\r'))--p;
        if(!p || bytes[p-1]=='\n' || bytes[p-1]=='}' || bytes[p-1]=='\\' ||
           (p>=2 && bytes[p-2]=='*' && bytes[p-1]=='/') ||
           (p==3 && bytes.compare(0,3,"\xef\xbb\xbf")==0))return true;
        if(bytes[p-1]==';' || (p>=6 && bytes.compare(p-6,6,"export")==0)) {
            const auto line=bytes.rfind('\n',p-1);
            if(bytes.find('"',line==string::npos?0:line+1)>=p)return true;
        }
    }
    return false;
}

// CXC emits the P1689 dependency set plus the ordered ordinary imports.
// A cached graph must agree on both views, even for a single provider.
inline bool parse_scan(const Json& doc,const string& target,NativeOrdinaryModuleUnit& unit) {
    try {
        if(!doc.is_object() || doc.size()!=3 || !number(doc.at("version"),1) ||
           !number(doc.at("revision"),0) || !doc.at("rules").is_array() || doc.at("rules").size()!=1)
            return false;
        const auto& rule=doc.at("rules").front();
        if(!rule.is_object() || rule.at("primary-output")!=target ||
           rule.size()!=2u+rule.contains("provides")+rule.contains("requires"))return false;
        string module;
        if(rule.contains("provides")) {
            const auto& rows=rule.at("provides");
            if(!rows.is_array() || rows.size()!=1 || !rows.front().is_object() || rows.front().size()!=2 ||
               !rows.front().at("is-interface").is_boolean() || rows.front().at("is-interface")!=true)
                return false;
            module=rows.front().at("logical-name").get<string>();
            if(!name_ok(module) || module=="cx.runtime")return false;
        }
        if(module.empty()!=unit.scope.empty())return false;
        std::set<string> names;
        if(rule.contains("requires")) {
            const auto& rows=rule.at("requires");
            if(!rows.is_array() || rows.empty() || rows.size()>32)return false;
            for(const auto& row:rows) {
                if(!row.is_object() || row.size()!=1)return false;
                auto name=row.at("logical-name").get<string>();
                if(!name_ok(name) || name==module || !names.insert(name).second)return false;
            }
        }
        const auto& ordered=rule.at("x-cxc-imports");
        if(!ordered.is_array() || ordered.size()!=names.size())return false;
        std::vector<NativeOrdinaryImport> imports;
        for(const auto& row:ordered) {
            if(!row.is_object() || row.size()!=2 || !row.at("reexport").is_boolean())return false;
            const auto name=row.at("logical-name").get<string>();
            const bool reexport=row.at("reexport").get<bool>();
            if(!names.erase(name) || (module.empty()&&reexport))return false;
            imports.push_back({name,{},reexport});
        }
        unit.imports=std::move(imports);
        unit.module=std::move(module);
        unit.scan=doc;
        return true;
    }catch(const Json::exception&){return false;}
}

inline void scan_unit(const Compiler& cc,Strings args,const Path& source,const Path& cwd,
                      const string& target,NativeOrdinaryModuleUnit& unit) {
    check(args.size()>=2 && args[args.size()-2]=="-c" && args.back()==u8(source),
          "ordinary module scan requires the exact source action");
    args.resize(args.size()-2);
    Temp temp;
    const auto ddi=temp.dir/"unit.ddi",pp=temp.dir/"unit.ii";
    args.insert(args.end(),{"-fmodules-ts","-E","-fdeps-format=cxc-p1689r5","-fdeps-file="+u8(ddi),
                            "-fdeps-target="+target,"-x","c++",u8(source),"-o",u8(pp)});
    const auto process=run_process(cc.exe,args,cwd);
    if(process.status)
        fail("module","ordinary module scan failed for "+unit.relative+": "+process.err.substr(0,4096));
    constexpr std::size_t limit=256*1024;
    check(native_dag_regular_bytes(ddi)<=limit,"ordinary module dependency rule exceeds scan budget");
    const auto doc=native_incremental_json(read(ddi),limit);
    if(!doc || !parse_scan(*doc,target,unit))
        fail("module","compiler module rule does not match selected interface for "+unit.relative);
}

struct Source {
    string package;
    NativeOrdinaryModuleUnit unit;
};

// Package scheduling already owns inter-package dependencies. Order local
// sources by their real provider edges, retaining source order for ties.
inline NativeOrdinaryModuleGraph order_units(const Plan& plan,std::vector<Source> sources) {
    std::map<string,std::size_t> providers;
    std::vector<std::size_t> needs(sources.size());
    std::vector<std::vector<std::size_t>> users(sources.size());
    for(std::size_t i=0;i<sources.size();++i) {
        const auto& u=sources[i].unit;
        if(!u.module.empty() && !providers.emplace(u.module,i).second)
            fail("module","duplicate selected module provider "+u.module);
    }
    for(const auto& [id,node]:plan.nodes) {
        if(installed_cps(node))continue;
        for(const auto& name:node.cfg.value("exports",Strings{})) {
            const auto it=providers.find(name);
            if(it==providers.end() || sources[it->second].package!=id || sources[it->second].unit.scope!="PUBLIC")
                fail("export",id+" declares "+name+" without a selected public interface");
        }
    }
    std::set<std::size_t> ready;
    for(std::size_t i=0;i<sources.size();++i) {
        const auto& u=sources[i].unit;
        const auto& owner=plan.nodes.at(sources[i].package);
        for(const auto& edge:u.imports) {
            const auto it=providers.find(edge.name);
            if(it==providers.end())fail("import",u.relative+" imports unobserved module "+edge.name);
            const auto& dep=sources[it->second];
            if((u.scope=="PUBLIC" || dep.package!=owner.id) && dep.unit.scope!="PUBLIC")
                fail("private",u.relative+" imports private module "+edge.name);
            if(dep.package!=owner.id) {
                if(std::find(owner.deps.begin(),owner.deps.end(),dep.package)==owner.deps.end())
                    fail("import",u.relative+" needs a direct dependency on "+dep.package+" for "+edge.name);
                if(u.scope=="PUBLIC" &&
                   std::find(owner.private_deps.begin(),owner.private_deps.end(),dep.package)!=owner.private_deps.end())
                    fail("private",u.relative+" exposes implementation-only dependency "+dep.package);
            }
            users[it->second].push_back(i);
            ++needs[i];
        }
        if(!needs[i])ready.insert(i);
    }
    NativeOrdinaryModuleGraph graph;
    std::size_t ordered=0;
    while(!ready.empty()) {
        const auto i=*ready.begin();
        ready.erase(ready.begin());
        graph[sources[i].package].push_back(std::move(sources[i].unit));
        ++ordered;
        for(const auto user:users[i])if(!--needs[user])ready.insert(user);
    }
    if(ordered!=sources.size())fail("cycle","cycle in selected ordinary module providers");
    return graph;
}
} // namespace ordinary_module_detail

// reuse returns a previous moduleScan only after the ordinary action, its
// physical inputs and the compiler products have matched the cache. A scan
// never authorizes object reuse or substitutes for the typed module facts.
template<class Reuse>
NativeOrdinaryModuleGraph native_ordinary_module_graph(const Plan& plan,const Compiler& cc,
        const Options& opt,bool cps_selected,const Strings& system_includes,Reuse&& reuse) {
    namespace detail=ordinary_module_detail;
    std::vector<detail::Source> sources;
    for(const auto& id:plan.order) {
        const auto& node=plan.nodes.at(id);
        if(installed_cps(node))continue;
        const auto& n=node.cfg.at("native");
        const bool modules=n.value("modules",false);
        const auto scopes=n.value("moduleInterfaces",Json::object());
        if(!scopes.is_object() || (!modules&&!scopes.empty()))
            fail("module","invalid module interface map in "+id);
        const auto directory=n.value("directory",string("."));
        const auto cwd=directory=="."?plan.root:local(plan.root,directory,"Native DAG compile directory");
        std::set<string> selected;
        for(const auto& relative:native_sources(n,opt.release).get<Strings>()) {
            if(sources.size()>=16383 || !selected.insert(relative).second)
                fail("module","duplicate or excessive selected source "+relative);
            sources.push_back({id,{relative,{},{},{},{}}});
            auto& unit=sources.back().unit;
            if(!modules)continue;
            if(scopes.contains(relative)) {
                unit.scope=scopes.at(relative).get<string>();
                if(unit.scope!="PUBLIC" && unit.scope!="PRIVATE")
                    fail("module","invalid ordinary module visibility for "+relative);
            }
            const auto source=local(plan.root,relative,"Native DAG source");
            if(unit.scope.empty()&&!detail::scan_candidate(source))continue;
            // This capability also provides the P1689 scanner, independent
            // of the provider and importer safety mode used after discovery.
            if(!native_bootstrap_dag(opt)||!native_ordinary_module_capability(cc.native_sdk_discovery))
                fail("module","selected compiler lacks ordinary module support for "+relative);
            if(source.extension()==".cppm"&&unit.scope.empty())
                fail("module","missing module-interfaces declaration for "+relative);
            auto args=native_dag_compile_arguments(plan,node,opt,cc,source,Path("object.o"),cps_selected,system_includes);
            args.resize(args.size()-2);
            const auto target=hash(Json::array({id,relative,args}).dump())+".o";
            const std::optional<Json> old=reuse(node,relative,args);
            if(old && detail::parse_scan(*old,target,unit))continue;
            detail::scan_unit(cc,std::move(args),source,cwd,target,unit);
        }
        for(const auto& [file,_]:scopes.items())
            if(!selected.contains(file))fail("module","module interface is not a selected source "+file);
    }
    return detail::order_units(plan,std::move(sources));
}
} // namespace cx
