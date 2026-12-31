// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_sqlite_data.hpp"
#include "catalog_http_local.hpp"
#include <cx/api/test_client.hpp>
#include <cx/json_profile.hpp>
#include <sqlite3.h>
#include <cassert>
#include <iostream>
#include <memory>
using namespace cx_index_local;
using Json=nlohmann::json;
namespace {
Json decode(const SqlitePackagePage& page){return Json::parse(page.json);}
Json providers(const Json& page){
    Json result=Json::array();
    for(const auto& item:page.at("items"))result.push_back(item.at("coordinate").at("provider"));
    return result;
}
void trace(const char* state,const Json& value){std::cout<<Json{{"state",state},{"value",value}}.dump()<<'\n';}
std::string bytes(const cx::http::Response& response){
    std::string text;for(auto b:response.body)text.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));return text;
}
}
int main(int argc,char** argv){
    assert(argc==2);const std::filesystem::path file=argv[1];
    auto read=SqliteSnapshotReader::open(file,"local","S1");assert(read);
    PackageQuery q;q.query="fmt";q.limit=2;
    auto first=read->packages(q);assert(first);
    const auto a=decode(*first);
    assert(a.at("snapshotId")=="S1"&&providers(a)==Json::array({"fixture-a","fixture-b"}));
    assert(a.at("items")[0].at("packageId")!=a.at("items")[1].at("packageId"));
    const auto cursor=a.at("pagination").at("nextCursor").get<std::string>();
    trace("first-S1-package-page",a);
    auto rest=q;rest.cursor=cursor;auto second=read->packages(rest);assert(second);
    const auto remaining=decode(*second);
    assert(providers(remaining)==Json::array({"fixture-c"})&&remaining.at("pagination").at("nextCursor").is_null());
    auto mismatch=rest;mismatch.provider="fixture-c";
    auto conflict=read->packages(mismatch);assert(!conflict&&conflict.error()==ReadError::cursor_conflict);
    cx::api::App app;assert(add_sqlite_catalog_current_route(app,file,"local"));cx::api::TestClient client(app);
    auto request=client.send(cx::api::TestRequest("GET","/api/v1/packages").query("query","fmt").query("limit","2"));
    assert(request&&request->response.status==200&&Json::parse(bytes(request->response))==a);
    auto unsupported=client.send(cx::api::TestRequest("GET","/api/v1/packages").query("target","x64"));
    assert(unsupported&&unsupported->response.status==422);
    auto no_pin=client.send(cx::api::TestRequest("GET","/api/v1/packages").query("cursor",cursor).query("query","fmt").query("limit","2"));
    assert(no_pin&&no_pin->response.status==400);
    // Trusted writer is fixture-only; it invokes the genuine canonical trigger.
    sqlite3* raw=nullptr;
    auto encoded=file.u8string();std::string filename(reinterpret_cast<const char*>(encoded.data()),encoded.size());
    assert(sqlite3_open_v2(filename.c_str(),&raw,SQLITE_OPEN_READWRITE,nullptr)==SQLITE_OK);
    std::unique_ptr<sqlite3,decltype(&sqlite3_close_v2)> writer(raw,sqlite3_close_v2);
    assert(sqlite3_exec(raw,"PRAGMA foreign_keys=ON; PRAGMA recursive_triggers=ON; BEGIN IMMEDIATE;",nullptr,nullptr,nullptr)==SQLITE_OK);
    sqlite3_stmt* statement=nullptr;assert(sqlite3_prepare_v2(raw,"INSERT INTO publish_snapshot VALUES(?,?,?,?)",-1,&statement,nullptr)==SQLITE_OK);
    std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> insert(statement,sqlite3_finalize);
    assert(sqlite3_bind_text(statement,1,"local",-1,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_bind_text(statement,2,"S2",-1,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_bind_text(statement,3,"S1",-1,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_bind_text(statement,4,R"({"snapshotId":"S2"})",-1,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_step(statement)==SQLITE_DONE);insert.reset();
    assert(sqlite3_exec(raw,"COMMIT",nullptr,nullptr,nullptr)==SQLITE_OK);
    assert(decode(*read->packages(rest))==remaining);
    auto old=client.send(cx::api::TestRequest("GET","/api/v1/packages").query("snapshot","S1")
                         .query("query","fmt").query("limit","2").query("cursor",cursor));
    assert(old&&old->response.status==200&&Json::parse(bytes(old->response))==remaining);
    trace("old-S1-page-after-publish-S2",remaining);
    auto newer=client.send(cx::api::TestRequest("GET","/api/v1/packages").query("query","fmt").query("limit","2"));
    assert(newer&&newer->response.status==200);
    const auto b=Json::parse(bytes(newer->response));
    assert(b.at("snapshotId")=="S2"&&providers(b)==Json::array({"fixture-a","fixture-aa"}));
    auto next_cursor=b.at("pagination").at("nextCursor").get<std::string>();
    auto next=client.send(cx::api::TestRequest("GET","/api/v1/packages").query("snapshot","S2").query("query","fmt")
                          .query("limit","2").query("cursor",next_cursor));
    assert(next&&next->response.status==200);
    const auto b_rest=Json::parse(bytes(next->response));
    assert(providers(b_rest)==Json::array({"fixture-b","fixture-c"}));
    assert(b_rest.at("items")[1].at("packageId")==remaining.at("items")[0].at("packageId"));
    assert(b_rest.at("items")[1].at("coverage")=="partial");
    assert(b_rest.at("pagination").at("nextCursor").is_null());
    trace("latest-S2-distinct-qualified-packages",Json{{"first",b},{"last",b_rest}});
    auto wrong_snapshot=client.send(cx::api::TestRequest("GET","/api/v1/packages").query("snapshot","S2")
                                    .query("query","fmt").query("limit","2").query("cursor",cursor));
    assert(wrong_snapshot&&wrong_snapshot->response.status==409);
    auto changed_filter=client.send(cx::api::TestRequest("GET","/api/v1/packages").query("snapshot","S1").query("provider","fixture-c")
                                    .query("query","fmt").query("limit","2").query("cursor",cursor));
    assert(changed_filter&&changed_filter->response.status==409);
    auto exact=client.send(cx::api::TestRequest("GET","/api/v1/packages").query("snapshot","S2").query("provider","fixture-c"));
    assert(exact&&exact->response.status==200);
    assert(providers(Json::parse(bytes(exact->response)))==Json::array({"fixture-c"}));
    auto malformed=client.send(cx::api::TestRequest("GET","/api/v1/packages").query("snapshot","S2").query("cursor","cp1:broken"));
    assert(malformed&&malformed->response.status==400);
    trace("status-controls",Json{{"without-pin",no_pin->response.status},{"unsupported",unsupported->response.status},
                                  {"wrong-snapshot",wrong_snapshot->response.status},{"changed-filter",changed_filter->response.status},
                                  {"malformed",malformed->response.status}});
}
