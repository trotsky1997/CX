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
Json ids(const Json& p){Json a=Json::array();for(const auto& item:p.at("items"))a.push_back(item.at("snapshotId"));return a;}
}
int main(int argc,char** argv){
    assert(argc==2);const std::filesystem::path file=argv[1];
    auto current=SqliteSnapshotReader::open(file,"local");auto newest=SqliteSnapshotReader::open(file,"local","S3");
    auto prior=SqliteSnapshotReader::open(file,"local","S2");assert(current&&newest&&prior);
    cx::api::App app;assert(add_sqlite_catalog_current_route(app,file,"local"));cx::api::TestClient client(app);
    SourceQuery q;q.limit=2;auto first=newest->snapshots(q);assert(first&&first->status==200);
    auto a=Json::parse(first->json);assert(a.at("snapshotId")=="S3"&&ids(a)==Json::array({"S3","S2"}));
    auto cursor=a.at("pagination").at("nextCursor").get<std::string>();q.cursor=cursor;
    auto rest=newest->snapshots(q);assert(rest&&rest->status==200);
    auto r=Json::parse(rest->json);assert(ids(r)==Json::array({"S1"})&&r.at("pagination").at("nextCursor").is_null());
    auto f=client.send(cx::api::TestRequest("GET","/api/v1/snapshots").query("limit","2"));
    auto n=client.send(cx::api::TestRequest("GET","/api/v1/snapshots").query("snapshot","S3").query("limit","2").query("cursor",cursor));
    assert(f&&f->response.status==200&&bytes(f->response)==first->json);
    assert(n&&n->response.status==200&&bytes(n->response)==rest->json);
    trace("S3-first",a);trace("S3-rest",r);
    auto old=prior->snapshots(SourceQuery{});assert(old&&old->status==200);
    auto p=Json::parse(old->json);assert(p.at("snapshotId")=="S2"&&ids(p)==Json::array({"S2","S1"}));
    auto old_rpc=client.send(cx::api::TestRequest("GET","/api/v1/snapshots").query("snapshot","S2"));
    assert(old_rpc&&old_rpc->response.status==200&&bytes(old_rpc->response)==old->json);trace("S2-pinned",p);
    auto current_rpc=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/current"));assert(current_rpc&&current_rpc->response.status==200);
    auto current_body=Json::parse(bytes(current_rpc->response));assert(current_body.at("item")==a.at("items")[0]);
    trace("current-agreement",current_body);
    auto stale=client.send(cx::api::TestRequest("GET","/api/v1/snapshots").query("snapshot","S2").query("limit","2").query("cursor",cursor));
    auto limit=client.send(cx::api::TestRequest("GET","/api/v1/snapshots").query("snapshot","S3").query("limit","1").query("cursor",cursor));
    auto unpinned=client.send(cx::api::TestRequest("GET","/api/v1/snapshots").query("limit","2").query("cursor",cursor));
    auto bad=client.send(cx::api::TestRequest("GET","/api/v1/snapshots").query("snapshot","S3").query("cursor","ch1:bad"));
    auto foreign=client.send(cx::api::TestRequest("GET","/api/v1/snapshots").query("snapshot","U1"));
    auto ready=client.send(cx::api::TestRequest("GET","/api/v1/snapshots").query("snapshot","S4"));
    assert(stale&&stale->response.status==409&&limit&&limit->response.status==409&&unpinned&&unpinned->response.status==400&&bad&&bad->response.status==400);
    assert(foreign&&foreign->response.status==404&&ready&&ready->response.status==404);
    trace("status-controls",Json{{"stale",stale->response.status},{"limit",limit->response.status},{"unpinned",unpinned->response.status},{"malformed",bad->response.status},{"foreign-channel",foreign->response.status},{"unpublished-ready",ready->response.status}});
}
