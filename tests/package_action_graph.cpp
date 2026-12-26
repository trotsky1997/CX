// SPDX-License-Identifier: Apache-2.0
#include "../src/package_action_graph.hpp"
#include <cassert>

int main(){
    using namespace cx;
    Plan p{};p.target=host();p.roots={"app"};p.order={"shared","left","right","host:tool","tests","app"};
    for(const auto& id:p.order){
        Node n{};n.id=id;n.alias=id;n.is_host=id=="host:tool";
        n.cfg={{"name",id},{"version","1.2.3"},{"cpp",26},{"features",{{"fast",false}}}};
        if(id=="app"){n.deps={"left","right"};n.private_deps={"right"};n.tools={"host:tool"};n.dev_deps={"tests"};}
        if(id=="left" || id=="right")n.deps={"shared"};
        p.nodes.emplace(id,std::move(n));
    }
    auto edge=[&](const string& from,const string& to,const string& alias,const string& role){
        p.dependency_edges.push_back({{"from",from},{"to",to},{"alias",alias},{"role",role},
                                       {"constraint","workspace"},{"selectedVersion","1.2.3"}});
    };
    edge("left","shared","shared","dependency");edge("right","shared","shared","dependency");
    edge("app","left","left","dependency");edge("app","right","right","private");
    edge("app","host:tool","tool","tool");edge("app","tests","tests","dev");
    const string request="linux-x64/app/-/26/native-strict/features/fast=false/dev";
    auto good=package_action_graph(p,request);
    assert(good["status"]=="resolved" && good["request"]==request);
    assert(good["roots"]==Json::array({"product/app"}));
    assert(good["actions"][0]["package"]=="shared" && good["actions"][3]["role"]=="host");
    assert(good["actions"][5]["needs"]==Json::array({"product/left","product/right","product/host:tool","product/tests"}));
    assert(good["work"]["selectedNodes"]==6 && good["work"]["dependencyEdges"]==6 &&
           good["work"]["actionNodes"]==6 && good["work"]["actionEdges"]==6 && good["work"]["topologyChecks"]==6);
    assert(good["actions"][5]["features"]["fast"]==false && package_only_resolution(p));
    auto reject=[&](const Plan& candidate){try{(void)package_action_graph(candidate,request);assert(false);}catch(const internal::Failure& e){assert(e.code=="graph");}};
    auto bad=p;bad.order[0]="left";reject(bad);
    bad=p;bad.order={"app","shared","left","right","host:tool","tests"};reject(bad);
    bad=p;bad.dependency_edges[0]["selectedVersion"]="wrong";reject(bad);
    bad=p;bad.dependency_edges[0]["to"]="unknown";reject(bad);
    bad=p;bad.dependency_edges[0]["constraint"]=nullptr;reject(bad);
    bad=p;bad.dependency_edges.erase(0);reject(bad);
    bad=p;bad.dependency_edges.push_back(p.dependency_edges[0]);reject(bad);
    bad=p;bad.nodes.at("app").private_deps.push_back("unknown");reject(bad);
    bad=p;bad.roots.push_back("missing");reject(bad);
    bad=p;bad.roots={"left"};reject(bad);
    bad=p;bad.dependency_edges[0]["role"]="tool";reject(bad);
    // Distinct authored aliases reaching one actual provider are kept as
    // resolver edges but produce a unique action prerequisite.
    auto aliases=p;auto e=aliases.dependency_edges[0];e["alias"]="other";
    aliases.dependency_edges.push_back(e);auto repeated=package_action_graph(aliases,request);
    assert(repeated["work"]["dependencyEdges"]==7 && repeated["work"]["actionEdges"]==6);
    assert(repeated["actions"][1]["needs"]==Json::array({"product/shared"}));
    auto partial=p;partial.issues={"conflict"};auto blocked=package_action_graph(partial,request);
    assert(blocked["status"]=="blocked" && blocked["actions"].empty() && blocked["order"].empty() && blocked["edges"].empty());
    partial=p;partial.missing_sources["absent"]={{"version","1.0.0"}};
    assert(package_action_graph(partial,request)["status"]=="blocked");
}
