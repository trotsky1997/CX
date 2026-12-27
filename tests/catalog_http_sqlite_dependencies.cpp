// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_local.hpp"
#include "catalog_http_sqlite_data.hpp"
#include <cx/api/test_client.hpp>
#include <cx/json_profile.hpp>
#include <cassert>
#include <iostream>
using Json=nlohmann::json;
using namespace cx_index_local;
namespace {
std::string bytes(const cx::http::Response& response){std::string t;for(auto b:response.body)t.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));return t;}
void trace(const char* state,const Json& value){std::cout<<Json{{"state",state},{"value",value}}.dump()<<'\n';}
void warnings(const Json& page){assert(page.at("warnings").size()==1&&page.at("warnings")[0].at("code")=="dependency-coverage-unknown");}
}
int main(int argc,char** argv){
    assert(argc==2);const std::filesystem::path file=argv[1];
    auto old=SqliteSnapshotReader::open(file,"local","S1");assert(old);
    DependencyQuery q;q.limit=2;
    auto first=old->dependencies("C-r1",q);assert(first&&first->status==200);
    auto a=Json::parse(first->json);warnings(a);
    assert(a.at("snapshotId")=="S1"&&a.at("items").size()==2);
    assert(a.at("items")[0].at("role")=="host"&&a.at("items")[1].at("role")=="host");
    assert(a.at("items")[0].at("raw").at("groupKind")=="any"&&a.at("items")[0].at("unresolved").is_null());
    assert(a.at("items")[1].at("unresolved")==true);
    auto cursor=a.at("pagination").at("nextCursor").get<std::string>();q.cursor=cursor;
    auto rest=old->dependencies("C-r1",q);assert(rest&&rest->status==200);
    auto r=Json::parse(rest->json);warnings(r);
    assert(r.at("items").size()==1&&r.at("items")[0].at("role")=="run"&&r.at("pagination").at("nextCursor").is_null());
    cx::api::App app;assert(add_sqlite_catalog_current_route(app,file,"local"));cx::api::TestClient client(app);
    const std::string path="/api/v1/releases/C-r1/dependencies";
    auto p=client.send(cx::api::TestRequest("GET",path).query("snapshot","S1").query("limit","2"));
    auto n=client.send(cx::api::TestRequest("GET",path).query("snapshot","S1").query("limit","2").query("cursor",cursor));
    assert(p&&p->response.status==200&&bytes(p->response)==first->json);
    assert(n&&n->response.status==200&&bytes(n->response)==rest->json);
    trace("S1-first",a);trace("S1-rest",r);
    auto host=client.send(cx::api::TestRequest("GET",path).query("snapshot","S1").query("role","host"));
    assert(host&&host->response.status==200);
    auto h=Json::parse(bytes(host->response));assert(h.at("items")==a.at("items"));trace("S1-host-filter",h);
    auto empty=client.send(cx::api::TestRequest("GET","/api/v1/releases/C-r2/dependencies"));
    assert(empty&&empty->response.status==200);
    auto e=Json::parse(bytes(empty->response));warnings(e);assert(e.at("snapshotId")=="S2"&&e.at("items").empty());trace("S2-empty-unknown",e);
    auto hist=client.send(cx::api::TestRequest("GET",path));assert(hist&&hist->response.status==422);
    auto stale=client.send(cx::api::TestRequest("GET",path).query("snapshot","S2").query("limit","2").query("cursor",cursor));
    auto changed=client.send(cx::api::TestRequest("GET",path).query("snapshot","S1").query("limit","2").query("role","host").query("cursor",cursor));
    auto owner=client.send(cx::api::TestRequest("GET","/api/v1/releases/A-r1/dependencies").query("snapshot","S1").query("limit","2").query("cursor",cursor));
    auto unpinned=client.send(cx::api::TestRequest("GET",path).query("limit","2").query("cursor",cursor));
    auto malformed=client.send(cx::api::TestRequest("GET",path).query("snapshot","S1").query("cursor","cd1:invalid"));
    auto unsupported=client.send(cx::api::TestRequest("GET",path).query("snapshot","S1").query("role","resolved"));
    assert(stale&&stale->response.status==409&&changed&&changed->response.status==409&&owner&&owner->response.status==409);
    assert(unpinned&&unpinned->response.status==400&&malformed&&malformed->response.status==400&&unsupported&&unsupported->response.status==422);
    trace("retained-owner-unknown",Json::parse(bytes(hist->response)));
    trace("status-controls",Json{{"changed-snapshot",stale->response.status},{"changed-role",changed->response.status},{"changed-owner",owner->response.status},{"missing-pin",unpinned->response.status},{"bad-cursor",malformed->response.status},{"unsupported-role",unsupported->response.status}});
}
