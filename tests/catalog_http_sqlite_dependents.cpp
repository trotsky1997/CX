// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_local.hpp"
#include "catalog_http_sqlite_data.hpp"
#include <cx/api/test_client.hpp>
#include <cx/http/query.hpp>
#include <cx/json_profile.hpp>
#include <cassert>
#include <iostream>
using Json=nlohmann::json;
using namespace cx_index_local;
namespace {
std::string bytes(const cx::http::Response& response){std::string t;for(auto b:response.body)t.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));return t;}
void trace(const char* state,const Json& value){std::cout<<Json{{"state",state},{"value",value}}.dump()<<'\n';}
std::string path(const std::string& id){cx::http::QueryOptions options;options.plus_as_space=false;auto x=cx::http::encode_component_bytes(id,options);assert(x);return "/api/v1/packages/"+*x+"/dependents";}
void warning(const Json& p){assert(p.at("warnings").size()==1&&p.at("warnings")[0].at("code")=="dependency-coverage-unknown");}
}
int main(int argc,char** argv){
    assert(argc==2);const std::filesystem::path file=argv[1];
    auto old=SqliteSnapshotReader::open(file,"local","S1");assert(old);
    PackageQuery all;auto packages=old->packages(all);assert(packages);
    auto p=Json::parse(packages->json);std::string b,c;
    for(const auto& item:p.at("items")){
        auto provider=item.at("coordinate").at("provider");
        if(provider=="fixture-b")b=item.at("packageId");else if(provider=="fixture-c")c=item.at("packageId");
    }
    assert(!b.empty()&&!c.empty()&&b!=c);
    DependencyQuery one;one.limit=1;auto first=old->dependents(b,one);assert(first&&first->status==200);
    auto a=Json::parse(first->json);warning(a);
    assert(a.at("items").size()==1&&a.at("items")[0].at("ownerReleaseId")=="A-r1");
    auto cursor=a.at("pagination").at("nextCursor").get<std::string>();one.cursor=cursor;
    auto rest=old->dependents(b,one);assert(rest&&rest->status==200);
    auto r=Json::parse(rest->json);assert(r.at("items").size()==1&&r.at("items")[0].at("ownerReleaseId")=="C-r1"&&r.at("pagination").at("nextCursor").is_null());
    for(const auto& [owner,expected]:std::array<std::pair<const char*,Json>,2>{{{"A-r1",a.at("items")[0]},{"C-r1",r.at("items")[0]}}}){
        auto direct=old->dependencies(owner,DependencyQuery{});assert(direct&&direct->status==200);
        bool found=false;auto d=Json::parse(direct->json);
        for(const auto& item:d.at("items"))if(item.at("recordId")==expected.at("recordId")){assert(item==expected);found=true;}
        assert(found&&expected.at("raw").at("sourceTargetPackageId")==b&&expected.at("unresolved").is_null());
    }
    cx::api::App app;assert(add_sqlite_catalog_current_route(app,file,"local"));cx::api::TestClient client(app);
    auto first_rpc=client.send(cx::api::TestRequest("GET",path(b)).query("snapshot","S1").query("limit","1"));
    auto rest_rpc=client.send(cx::api::TestRequest("GET",path(b)).query("snapshot","S1").query("limit","1").query("cursor",cursor));
    assert(first_rpc&&first_rpc->response.status==200&&bytes(first_rpc->response)==first->json);
    assert(rest_rpc&&rest_rpc->response.status==200&&bytes(rest_rpc->response)==rest->json);
    trace("S1-first",a);trace("S1-rest",r);
    auto host=client.send(cx::api::TestRequest("GET",path(b)).query("snapshot","S1").query("role","host"));
    assert(host&&host->response.status==200);auto h=Json::parse(bytes(host->response));assert(h.at("items")==r.at("items"));trace("S1-host",h);
    auto latest=client.send(cx::api::TestRequest("GET",path(b)));assert(latest&&latest->response.status==200);
    auto newp=Json::parse(bytes(latest->response));assert(newp.at("snapshotId")=="S2"&&newp.at("items")==a.at("items"));trace("S2-current",newp);
    auto distinct=client.send(cx::api::TestRequest("GET",path(c)));assert(distinct&&distinct->response.status==200);
    auto empty=Json::parse(bytes(distinct->response));warning(empty);assert(empty.at("items").empty());trace("S2-same-name-distinct-empty",empty);
    auto stale=client.send(cx::api::TestRequest("GET",path(b)).query("snapshot","S2").query("limit","1").query("cursor",cursor));
    auto role=client.send(cx::api::TestRequest("GET",path(b)).query("snapshot","S1").query("limit","1").query("role","host").query("cursor",cursor));
    auto target=client.send(cx::api::TestRequest("GET",path(c)).query("snapshot","S1").query("limit","1").query("cursor",cursor));
    auto unpinned=client.send(cx::api::TestRequest("GET",path(b)).query("limit","1").query("cursor",cursor));
    auto wrongkind=client.send(cx::api::TestRequest("GET",path(b)).query("snapshot","S1").query("cursor","cd1:abcd"));
    auto badrole=client.send(cx::api::TestRequest("GET",path(b)).query("role","possible"));
    assert(stale&&stale->response.status==409&&role&&role->response.status==409&&target&&target->response.status==409);
    assert(unpinned&&unpinned->response.status==400&&wrongkind&&wrongkind->response.status==400&&badrole&&badrole->response.status==422);
    trace("status-controls",Json{{"snapshot",stale->response.status},{"role",role->response.status},{"target",target->response.status},{"pin",unpinned->response.status},{"kind",wrongkind->response.status},{"unsupported-role",badrole->response.status}});
}
