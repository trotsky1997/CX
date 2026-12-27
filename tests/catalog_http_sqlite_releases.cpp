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
std::string path(const std::string& id){
    cx::http::QueryOptions options;options.plus_as_space=false;auto segment=cx::http::encode_component_bytes(id,options);assert(segment);
    return "/api/v1/packages/"+*segment+"/versions";
}
Json ids(const Json& page){Json out=Json::array();for(const auto& row:page.at("items"))out.push_back(row.at("releaseId"));return out;}
}
int main(int argc,char** argv){
    assert(argc==2);const std::filesystem::path file=argv[1];
    auto old=SqliteSnapshotReader::open(file,"local","S1");auto current=SqliteSnapshotReader::open(file,"local");assert(old&&current);
    PackageQuery all;auto packages=old->packages(all);assert(packages);
    std::string c,a;const auto package_page=Json::parse(packages->json);
    for(const auto& item:package_page.at("items")){
        auto provider=item.at("coordinate").at("provider");
        if(provider=="fixture-c")c=item.at("packageId");else if(provider=="fixture-a")a=item.at("packageId");
    }
    assert(!c.empty()&&!a.empty()&&a!=c);
    ReleaseQuery q;q.limit=2;
    auto first=old->releases(c,q);assert(first&&first->status==200);
    const auto f=Json::parse(first->json);
    assert(f.at("snapshotId")=="S1"&&ids(f)==Json::array({"C-r0-unknown","C-r1"}));
    const auto cursor=f.at("pagination").at("nextCursor").get<std::string>();q.cursor=cursor;
    auto rest=old->releases(c,q);assert(rest&&rest->status==200);
    const auto r=Json::parse(rest->json);
    assert(ids(r)==Json::array({"C-r1-variant"})&&r.at("pagination").at("nextCursor").is_null());
    cx::api::App app;assert(add_sqlite_catalog_current_route(app,file,"local"));cx::api::TestClient client(app);
    auto first_rpc=client.send(cx::api::TestRequest("GET",path(c)).query("snapshot","S1").query("limit","2"));
    assert(first_rpc&&first_rpc->response.status==200&&bytes(first_rpc->response)==first->json);
    auto rest_rpc=client.send(cx::api::TestRequest("GET",path(c)).query("snapshot","S1").query("limit","2").query("cursor",cursor));
    assert(rest_rpc&&rest_rpc->response.status==200&&bytes(rest_rpc->response)==rest->json);
    trace("S1-first",f);trace("S1-rest",r);
    auto fresh=client.send(cx::api::TestRequest("GET",path(c)));assert(fresh&&fresh->response.status==200);
    const auto latest=Json::parse(bytes(fresh->response));assert(latest.at("snapshotId")=="S2"&&ids(latest)==Json::array({"C-r2"}));
    trace("S2-current",latest);
    auto other=client.send(cx::api::TestRequest("GET",path(a)));assert(other&&other->response.status==200);
    const auto independent=Json::parse(bytes(other->response));assert(ids(independent)==Json::array({"A-r1"}));
    trace("S2-independent",independent);
    auto changed=client.send(cx::api::TestRequest("GET",path(a)).query("snapshot","S1").query("limit","2").query("cursor",cursor));
    auto stale=client.send(cx::api::TestRequest("GET",path(c)).query("snapshot","S2").query("limit","2").query("cursor",cursor));
    auto limit=client.send(cx::api::TestRequest("GET",path(c)).query("snapshot","S1").query("limit","1").query("cursor",cursor));
    auto unpinned=client.send(cx::api::TestRequest("GET",path(c)).query("limit","2").query("cursor",cursor));
    auto malformed=client.send(cx::api::TestRequest("GET",path(c)).query("snapshot","S1").query("cursor","cr1:broken"));
    auto unsupported=client.send(cx::api::TestRequest("GET",path(c)).query("sort","newest"));
    auto unknown=client.send(cx::api::TestRequest("GET",path("unrepresented")));
    assert(changed&&changed->response.status==409&&stale&&stale->response.status==409&&limit&&limit->response.status==409);
    assert(unpinned&&unpinned->response.status==400&&malformed&&malformed->response.status==400&&unsupported&&unsupported->response.status==422);
    assert(unknown&&unknown->response.status==422&&Json::parse(bytes(unknown->response)).at("code")=="package-coverage-unknown");
    trace("status-controls",Json{{"changed-package",changed->response.status},{"changed-snapshot",stale->response.status},{"changed-limit",limit->response.status},{"missing-pin",unpinned->response.status},{"bad-cursor",malformed->response.status},{"unsupported-order",unsupported->response.status},{"unknown-package",unknown->response.status}});
}
