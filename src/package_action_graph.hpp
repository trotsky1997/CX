// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <tuple>
#include <algorithm>

namespace cx {
// Distinguish the package-only resolution contract from the already
// validated native independent application/test lock contract.
inline bool package_only_resolution(const Plan& plan) {
    if(!plan.dependency_edges.empty() || plan.nodes.size()!=plan.roots.size() ||
       plan.target.id!=host().id)return true;
    for(const auto& [id,node]:plan.nodes){
        const auto native=node.cfg.value("native",Json::object());
        const auto kind=native.value("kind",string{});
        if(node.is_host || !node.registry.is_null() || native.value("modules",false) ||
           (kind!="app" && kind!="test"))return true;
    }
    return false;
}
// Package-level action identities are the resolver's selected Node IDs.
// No compiler invocation, scheduling, identity digest or second resolution.
inline Json package_action_graph(const Plan& plan,const std::string& request) {
    Json graph={{"schema","cx-package-action-graph/1"},{"request",request},
                {"target",plan.target.id},{"status","blocked"},
                {"roots",Json::array()},{"actions",Json::array()},{"order",Json::array()},
                {"edges",Json::array()}};
    auto& work=graph["work"]={{"selectedNodes",plan.nodes.size()},{"dependencyEdges",plan.dependency_edges.size()},
                            {"actionNodes",0},{"actionEdges",0},{"topologyChecks",0}};
    if(!plan.issues.empty() || !plan.missing_sources.empty())return graph;
    if(!plan.dependency_edges.is_array() || plan.roots.empty() || plan.order.size()!=plan.nodes.size())
        fail("graph","invalid selected dependency graph shape");
    using Edge=std::tuple<string,string,string>;
    std::set<Edge> expected,observed,coverage;
    std::set<std::tuple<string,string,string,string>> declarations;
    std::map<string,std::size_t> positions;
    std::map<string,Strings> needs;
    for(std::size_t i=0;i<plan.order.size();++i){
        const auto& id=plan.order[i];
        if(id.empty() || !plan.nodes.contains(id) || !positions.emplace(id,i).second ||
           plan.nodes.at(id).id!=id)fail("graph","invalid selected package order: "+id);
    }
    for(const auto& [id,node]:plan.nodes){
        const std::set<string> private_deps(node.private_deps.begin(),node.private_deps.end());
        const std::set<string> public_and_private(node.deps.begin(),node.deps.end());
        for(const auto& child:private_deps)
            if(!public_and_private.contains(child))fail("graph","unbound private dependency of "+id+": "+child);
        for(const auto& child:node.deps)expected.emplace(id,child,"dependency");
        for(const auto& child:private_deps)expected.emplace(id,child,"private");
        for(const auto& child:node.dev_deps)expected.emplace(id,child,"dev");
        for(const auto& child:node.tools)expected.emplace(id,child,"tool");
    }
    try {
        for(const auto& row:plan.dependency_edges) {
            const auto from=row.at("from").get<string>(),to=row.at("to").get<string>();
            const auto role=row.at("role").get<string>(),alias=row.at("alias").get<string>();
            if(alias.empty() || !positions.contains(from) || !positions.contains(to) ||
               !expected.contains({from,to,role}) || !declarations.emplace(from,to,role,alias).second ||
               row.at("constraint").is_null() || row.at("selectedVersion")!=plan.nodes.at(to).cfg.at("version"))
                fail("graph","invalid resolved dependency record for "+from+" -> "+to);
            work["topologyChecks"]=work["topologyChecks"].get<std::size_t>()+1;
            if(positions.at(to)>=positions.at(from))fail("graph","dependency order is not provider-first: "+from+" -> "+to);
            coverage.emplace(from,to,role);
            if(role=="private")coverage.emplace(from,to,"dependency");
            if(observed.emplace(from,to,role).second)
                graph["edges"].push_back({{"from","product/"+from},{"to","product/"+to},{"role",role}});
            needs[from].push_back(to);
        }
    }catch(const Json::exception&){fail("graph","malformed resolved dependency record");}
    if(coverage!=expected)fail("graph","resolved dependency records do not cover selected adjacency");
    std::set<string> roots,reachable;
    Strings queue;
    for(const auto& id:plan.roots){
        if(!positions.contains(id) || !roots.insert(id).second)fail("graph","invalid selected root: "+id);
        graph["roots"].push_back("product/"+id);
        reachable.insert(id);queue.push_back(id);
    }
    for(std::size_t i=0;i<queue.size();++i){
        // The resolver may use different aliases to reach the same provider.
        // Build readiness requires one prerequisite, not repeated actions.
        auto& children=needs[queue[i]];
        std::sort(children.begin(),children.end(),[&](const auto& a,const auto& b){return positions.at(a)<positions.at(b);});
        children.erase(std::unique(children.begin(),children.end()),children.end());
        for(const auto& child:children)if(reachable.insert(child).second)queue.push_back(child);
    }
    if(reachable.size()!=plan.nodes.size())fail("graph","unselected package in resolved action closure");
    for(const auto& id:plan.order){
        const auto& n=plan.nodes.at(id);
        Strings prerequisites;
        for(const auto& dep:needs.at(id))prerequisites.push_back("product/"+dep);
        const auto action="product/"+id;
        graph["order"].push_back(action);
        graph["actions"].push_back({{"id",action},{"package",id},{"version",n.cfg.at("version")},
                                    {"role",n.is_host?"host":"target"},{"target",n.is_host?host().id:plan.target.id},
                                    {"cpp",n.cfg.at("cpp")},{"features",n.cfg.value("features",Json::object())},
                                    {"needs",prerequisites}});
    }
    graph["status"]="resolved";
    work["actionNodes"]=graph["actions"].size();
    work["actionEdges"]=graph["edges"].size();
    return graph;
}
}
