// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_local.hpp"
#include "catalog_http_sqlite_data.hpp"
#include <cx/api/test_client.hpp>
#include <cx/json_profile.hpp>
#include <cassert>
#include <iostream>
using Json=nlohmann::json;using namespace cx_index_local;
static std::string bytes(const cx::http::Response& response){std::string t;for(auto b:response.body)t.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));return t;}
static void trace(const char* state,const Json& value){std::cout<<Json{{"state",state},{"value",value}}.dump()<<'\n';}
int main(int argc,char** argv){
    assert(argc==2);const std::filesystem::path file=argv[1];auto s2=SqliteSnapshotReader::open(file,"local","S2");assert(s2);
    SourceQuery q;q.limit=1;auto first=s2->snapshot_diff("S1",q);assert(first&&first->status==200);
    auto a=Json::parse(first->json);q.cursor=a.at("pagination").at("nextCursor").get<std::string>();
    auto rest=s2->snapshot_diff("S1",q);assert(rest&&rest->status==200);
    cx::api::App app;assert(add_sqlite_catalog_current_route(app,file,"local"));cx::api::TestClient client(app);
    auto f=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/S2/diff").query("from","S1").query("limit","1"));
    auto n=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/S2/diff").query("from","S1").query("limit","1").query("cursor",*q.cursor));
    assert(f&&f->response.status==200&&bytes(f->response)==first->json);
    assert(n&&n->response.status==200&&bytes(n->response)==rest->json);trace("S2-first",a);trace("S2-rest",Json::parse(rest->json));
    auto u=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/S3/diff").query("from","S2"));assert(u&&u->response.status==200);trace("S3-explicit-update",Json::parse(bytes(u->response)));
    auto nonparent=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/S3/diff").query("from","S1"));
    auto absent=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/S3/diff").query("from","U1"));
    auto foreign=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/U1/diff").query("from","S1"));
    auto missing=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/S3/diff"));
    auto stale=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/S3/diff").query("from","S2").query("limit","1").query("cursor",*q.cursor));
    assert(nonparent&&nonparent->response.status==422&&absent&&absent->response.status==404&&foreign&&foreign->response.status==404);
    assert(missing&&missing->response.status==400&&stale&&stale->response.status==409);
    trace("controls",Json{{"nonparent",nonparent->response.status},{"foreign-from",absent->response.status},{"foreign-pin",foreign->response.status},{"missing-from",missing->response.status},{"stale",stale->response.status}});
}
