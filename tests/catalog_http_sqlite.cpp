// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_local.hpp"
#include "catalog_http_sqlite_data.hpp"
#include <cx/api/test_client.hpp>
#include <cx/json_profile.hpp>
#include <sqlite3.h>
#include <cassert>
#include <iostream>
#include <memory>
using namespace cx_index_local;
using Json=nlohmann::json;
namespace {
Json decode(const SqliteSnapshot& snapshot){return Json::parse(snapshot.current_json);}
std::string bytes(const cx::http::Response& response){
    std::string result;for(auto b:response.body)result.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));return result;
}
void trace(const char* state,const Json& body){std::cout<<Json{{"state",state},{"body",body}}.dump()<<'\n';}
void check_scopes(const Json& metadata,const char* current){
    assert(metadata.at("coverage").at("status")=="unknown");
    const auto& sources=metadata.at("coverage").at("sources");
    assert(sources.size()==2&&sources[0].at("provider")=="conan"&&sources[1].at("provider")=="vcpkg");
    for(const auto& source:sources){
        assert(source.at("current")==current&&source.at("history")=="unknown"&&source.at("target")=="unknown");
        assert(source.at("observedRecordCount").is_null());
    }
    assert(sources[0].at("sourceId")!=sources[1].at("sourceId"));
}
}
int main(int argc,char** argv){
    assert(argc==2);const std::filesystem::path file=argv[1];
    auto reader=SqliteSnapshotReader::open(file,"fixture");
    assert(reader);
    auto first=reader->read();assert(first&&first->id=="A");
    const auto first_json=decode(*first);
    check_scopes(first_json,"complete");
    assert(first_json.at("item").at("publishedAt").is_string());
    trace("pinned-A",first_json);
    auto staging=SqliteSnapshotReader::open(file,"fixture","B");
    assert(!staging&&staging.error()==ReadError::snapshot_not_found);
    auto absent=SqliteSnapshotReader::open(file,"fixture","missing");
    assert(!absent&&absent.error()==ReadError::snapshot_not_found);
    auto missing_channel=SqliteSnapshotReader::open(file,"missing-channel");
    assert(!missing_channel&&missing_channel.error()==ReadError::publication_unavailable);

    cx::api::App app;assert(add_sqlite_catalog_current_route(app,file,"fixture"));
    cx::api::TestClient client(app);
    auto current=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/current"));
    assert(current&&current->response.status==200&&bytes(current->response)==first->current_json);
    auto etag=current->response.headers.first("ETag");assert(etag);
    auto cached=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/current").header("If-None-Match",std::string(*etag)));
    assert(cached&&cached->response.status==304&&cached->response.body.empty());
    trace("actual-app-current",Json{{"status",current->response.status},{"etag",std::string(*etag)},{"conditional",cached->response.status}});
    const std::string tagA(*etag);
    const std::string policy="private, max-age=0, must-revalidate";
    assert(current->response.headers.first("Cache-Control")==policy);
    auto conditional=[&](const char* state,const std::vector<std::string>& fields,unsigned status,
                         const std::string& selected_tag,const std::string& selected_json){
        cx::api::TestRequest request("GET","/api/v1/snapshots/current");
        for(const auto& field:fields)request.header("If-None-Match",field);
        auto result=client.send(std::move(request));assert(result&&result->response.status==status);
        const auto& response=result->response;
        const auto observed_tag=response.headers.first("ETag");
        const auto cache=response.headers.first("Cache-Control");
        if(status==400){
            assert(!observed_tag&&cache=="no-store");
            assert(Json::parse(bytes(response)).at("code")=="invalid-conditional");
        }else{
            assert(observed_tag==selected_tag&&cache==policy);
            if(status==304)assert(response.body.empty());
            else assert(bytes(response)==selected_json);
        }
        trace(state,Json{{"requestFields",fields},{"status",response.status},
            {"etag",observed_tag?Json(std::string(*observed_tag)):Json(nullptr)},
            {"cache",cache?Json(std::string(*cache)):Json(nullptr)},{"bodyBytes",response.body.size()}});
    };
    conditional("matching-second-field",{"\"unrelated\"",tagA},304,tagA,first->current_json);
    conditional("weak-comparison", {tagA.substr(2)},304,tagA,first->current_json);
    conditional("list-match",{"\"unrelated\", "+tagA},304,tagA,first->current_json);
    conditional("wildcard",{"*"},304,tagA,first->current_json);
    conditional("malformed-list",{"invalid"},400,tagA,first->current_json);
    conditional("nonmatching-list",{"\"unrelated\", W/\"another\""},200,tagA,first->current_json);
    // Trusted fixture writer invokes actual DB publication trigger, never
    // through an API route. Old real read transaction stays pinned.
    sqlite3* raw=nullptr;
    const auto encoded=file.u8string();
    const std::string filename(reinterpret_cast<const char*>(encoded.data()),encoded.size());
    assert(sqlite3_open_v2(filename.c_str(),&raw,SQLITE_OPEN_READWRITE,nullptr)==SQLITE_OK);
    std::unique_ptr<sqlite3,decltype(&sqlite3_close_v2)> writer(raw,sqlite3_close_v2);
    assert(sqlite3_exec(raw,"PRAGMA foreign_keys=ON; PRAGMA recursive_triggers=ON; BEGIN IMMEDIATE;",nullptr,nullptr,nullptr)==SQLITE_OK);
    sqlite3_stmt* statement=nullptr;
    assert(sqlite3_prepare_v2(raw,"INSERT INTO publish_snapshot VALUES(?,?,?,?)",-1,&statement,nullptr)==SQLITE_OK);
    std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> insertion(statement,sqlite3_finalize);
    assert(sqlite3_bind_text(statement,1,"fixture",-1,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_bind_text(statement,2,"B",-1,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_bind_text(statement,3,"A",-1,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_bind_text(statement,4,R"({"snapshotId":"B"})",-1,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_step(statement)==SQLITE_DONE);
    insertion.reset();assert(sqlite3_exec(raw,"COMMIT",nullptr,nullptr,nullptr)==SQLITE_OK);
    auto still=reader->read();assert(still&&still->current_json==first->current_json);
    trace("actual-reader-A-after-publish-B",decode(*still));
    auto next=SqliteSnapshotReader::open(file,"fixture");assert(next);
    auto second=next->read();assert(second&&second->id=="B");check_scopes(decode(*second),"partial");
    trace("new-reader-B",decode(*second));
    auto exact=SqliteSnapshotReader::open(file,"fixture","A");assert(exact);
    auto retained=exact->read();assert(retained&&retained->current_json==first->current_json);
    auto fresh=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/current").header("If-None-Match",std::string(*etag)));
    assert(fresh&&fresh->response.status==200&&bytes(fresh->response)==second->current_json);
    auto etagB=fresh->response.headers.first("ETag");assert(etagB&&*etagB!=tagA);
    conditional("stale-A-after-B",{tagA},200,std::string(*etagB),second->current_json);
    conditional("matching-new-B",{std::string(*etagB)},304,std::string(*etagB),second->current_json);
    trace("actual-app-new-current",Json{{"status",fresh->response.status},{"body",Json::parse(bytes(fresh->response))}});
    auto bad=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/current").query("snapshot","A"));
    assert(bad&&bad->response.status==400);
    const auto bad_body=Json::parse(bytes(bad->response));
    assert(bad_body.at("code")=="invalid-query");
    trace("actual-app-invalid-query",Json{{"status",bad->response.status},{"body",bad_body}});
    const auto nonexistent=file.parent_path()/"does-not-exist.sqlite";
    assert(!std::filesystem::exists(nonexistent));
    auto invalid=SqliteSnapshotReader::open(nonexistent,"fixture");
    assert(!invalid&&!std::filesystem::exists(nonexistent));
}
