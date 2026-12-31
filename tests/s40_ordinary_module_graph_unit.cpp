// SPDX-License-Identifier: Apache-2.0
// Re-read the project reader's selected actions and the real CXC sidecars.
// Build with the physical CX path, digest and JSON owners (see the CLI).
#include "native_ordinary_module_graph.hpp"
#include <iostream>

using namespace cx;
namespace module_checks = cx::ordinary_module_detail;

int main(int argc,char** argv) {
    if(argc!=3)return 2;
    try {
        const Path probe=path(argv[1]),scans=path(argv[2]);
        auto read_json=[](const Path& file) {
            const auto value=native_incremental_json(read(file));
            if(!value)fail("test","invalid JSON "+u8(file));
            return *value;
        };
        auto models=read_json(probe/"packages.json");
        auto manifest=read_json(probe/"inventory.json");
        Plan plan;
        std::map<string,std::set<string>> selected;
        for(const auto& [id,cfg]:models.items()) {
            auto& node=plan.nodes[id];
            node.id=id;
            node.cfg=cfg;
            for(const auto& [child,_]:cfg.at("dependencies").items())node.deps.push_back(child);
            for(const auto& file:cfg.at("native").at("sources").get<Strings>())
                module_checks::check(selected[id].insert(file).second,"duplicate package source");
        }
        std::map<string,Path> providers;
        std::map<std::size_t,std::size_t> inventory;
        std::vector<module_checks::Source> sources;
        std::size_t imports=0,exports=0;
        const auto& actions=manifest.at("actions");
        for(std::size_t i=0;i<actions.size();++i)
            module_checks::check(inventory.emplace(actions[i].at("index").get<std::size_t>(),i).second,
                          "duplicate source index");
        for(const auto& [index,i]:inventory) {
            const auto& action=actions.at(i);
            const auto id=action.at("target").get<string>(),relative=action.at("relative").get<string>();
            module_checks::check(selected.at(id).erase(relative)==1,"unselected source in action inventory");
            const auto source=path(action.at("source").get<string>());
            const auto& n=models.at(id).at("native");
            const auto scopes=n.value("moduleInterfaces",Json::object());
            sources.push_back({id,{relative,{},scopes.value(relative,string{}),{},{}}});
            auto& unit=sources.back().unit;
            const bool candidate=n.value("modules",false)&&(!unit.scope.empty()||module_checks::scan_candidate(source));
            module_checks::check(candidate==!unit.scope.empty(),"unexpected ordinary module scan candidate");
            if(!candidate)continue;
            const auto base=u8(source.filename());
            const auto scan=read_json(scans/(base+".ddi"));
            module_checks::check(module_checks::parse_scan(scan,base+".o",unit),"ordinary P1689 scan rejected");
            module_checks::check(!module_checks::parse_scan(scan,"different.o",unit),"accepted different primary output");
            auto invalid=scan;
            invalid["rules"][0]["x-cxc-imports"].push_back({{"logical-name","bad"},{"reexport",false}});
            module_checks::check(!module_checks::parse_scan(invalid,base+".o",unit),"accepted contradictory import views");
            const auto key=std::to_string(index);
            const auto dir=probe/"actions"/(string(key.size()<4?4-key.size():0,'0')+key+"-"+base);
            module_checks::check(providers.emplace(unit.module,dir).second,"duplicate provider");
        }
        for(const auto& [_,files]:selected)module_checks::check(files.empty(),"missing selected action");
        for(std::size_t index=0;index<sources.size();++index) {
            auto& u=sources[index].unit;
            if(u.module.empty())continue;
            const auto& dir=providers.at(u.module);
            for(auto& edge:u.imports)edge.bmi=providers.at(edge.name)/"module.bmi";
            const auto& row=actions.at(inventory.at(index));
            const auto report=verify_native_ordinary_module(u.module,row.at("edition").get<int>(),
                path(row.at("source").get<string>()),dir/"unit.o",dir/"module.bmi",
                dir/"provider.json",dir/"dependencies.json",u.imports);
            imports+=u.imports.size();
            exports+=report.at("exportedNames").get<std::size_t>();
        }
        const auto ordered=module_checks::order_units(plan,sources);
        std::size_t count=0;
        for(const auto& [id,rows]:ordered) {
            std::set<string> own,seen;
            for(const auto& row:rows)if(!row.module.empty())own.insert(row.module);
            for(const auto& row:rows) {
                for(const auto& edge:row.imports)
                    module_checks::check(!own.contains(edge.name)||seen.contains(edge.name),"local provider out of order");
                if(!row.module.empty())seen.insert(row.module);
                ++count;
            }
        }
        module_checks::check(count==sources.size()&&ordered.size()==models.size()&&providers.size()==20,
                      "incomplete project graph");
        auto find=[](auto& rows,const string& name)->auto& {
            for(auto& row:rows)if(row.unit.module==name)return row;
            fail("test","missing graph witness "+name);
        };
        auto reject=[&](const string& code,auto alter){
            auto graph=sources;
            auto changed=plan;
            alter(graph,changed);
            try {(void)module_checks::order_units(changed,graph);}
            catch(const internal::Failure& e){if(e.code==code)return;throw;}
            fail("test","accepted inconsistent module graph");
        };
        reject("cycle",[&](auto& w,auto&){find(w,"cx.model.capnp").unit.imports.push_back({"cx.model.capnp.stream",{},true});});
        reject("import",[&](auto& w,auto&){find(w,"cx.http").unit.imports.push_back({"bad",{},false});});
        reject("module",[&](auto& w,auto&){find(w,"cx.net").unit.module="cx.core";});
        reject("private",[&](auto& w,auto& p){
            find(w,"cx.core").unit.scope="PRIVATE";
            p.nodes.at("cx-core").cfg["exports"]=Json::array();
        });
        reject("import",[](auto&,auto& p){p.nodes.at("cx-net").deps={};});
        reject("private",[](auto&,auto& p){p.nodes.at("cx-net").private_deps={"cx-core"};});
        std::cout<<"packages="<<models.size()<<" units="<<count<<" providers="<<providers.size()
                 <<" imports="<<imports<<" exports="<<exports<<" graph-refusals=6\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
