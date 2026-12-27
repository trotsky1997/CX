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
std::string path(const std::string& id){cx::http::QueryOptions options;options.plus_as_space=false;auto x=cx::http::encode_component_bytes(id,options);assert(x);return "/api/v1/sources/"+*x;}
}
int main(int argc,char** argv){
    assert(argc==2);const std::filesystem::path file=argv[1];
    auto old=SqliteSnapshotReader::open(file,"local","S1");assert(old);
    SourceQuery q;q.limit=2;auto first=old->sources(q);assert(first&&first->status==200);
    auto a=Json::parse(first->json);assert(a.at("snapshotId")=="S1"&&a.at("items").size()==2);
    auto cursor=a.at("pagination").at("nextCursor").get<std::string>();q.cursor=cursor;
    auto next=old->sources(q);assert(next&&next->status==200);auto r=Json::parse(next->json);assert(r.at("items").size()==2&&r.at("pagination").at("nextCursor").is_null());
    cx::api::App app;assert(add_sqlite_catalog_current_route(app,file,"local"));cx::api::TestClient client(app);
    auto f=client.send(cx::api::TestRequest("GET","/api/v1/sources").query("snapshot","S1").query("limit","2"));
    auto n=client.send(cx::api::TestRequest("GET","/api/v1/sources").query("snapshot","S1").query("limit","2").query("cursor",cursor));
    assert(f&&f->response.status==200&&bytes(f->response)==first->json);
    assert(n&&n->response.status==200&&bytes(n->response)==next->json);
    trace("S1-first",a);trace("S1-rest",r);
    std::string blocked,active_c;
    for(const auto& page:{a,r})for(const auto& item:page.at("items")){
        const auto& cov=item.at("coverage");auto id=cov.at("sourceId").get<std::string>();
        auto detail=client.send(cx::api::TestRequest("GET",path(id)).query("snapshot","S1"));
        assert(detail&&detail->response.status==200);
        auto body=Json::parse(bytes(detail->response));assert(body.at("kind")=="source-detail"&&body.at("item")==item&&body.at("coverage")==page.at("coverage"));
        trace("S1-exact-detail",body);
        if(cov.at("provider")=="fixture-c"){
            if(cov.at("current")=="blocked")blocked=id;
            else active_c=id;
        }
    }
    assert(!blocked.empty()&&!active_c.empty()&&blocked!=active_c);
    auto scoped=[&](const std::string& id,const std::string& snapshot,std::optional<std::string> ifnone=std::nullopt){
        cx::api::TestRequest request("GET",path(id));if(!snapshot.empty())request.query("snapshot",snapshot);
        if(ifnone)request.header("If-None-Match",*ifnone);
        auto result=client.send(std::move(request));assert(result);return result->response;
    };
    auto first_pin=scoped(active_c,"S1"),other_pin=scoped(blocked,"S1"),second_pin=scoped(active_c,"S2");
    assert(first_pin.status==200&&other_pin.status==200&&second_pin.status==200);
    const std::string policy="private, max-age=0, must-revalidate";
    auto tag_of=[&](const cx::http::Response& response){
        auto tag=response.headers.first("ETag");assert(tag&&tag->starts_with("W/")&&response.headers.first("Cache-Control")==policy);
        return std::string(*tag);
    };
    const std::string first_tag=tag_of(first_pin),other_tag=tag_of(other_pin),second_tag=tag_of(second_pin);
    assert(first_tag!=other_tag&&first_tag!=second_tag&&other_tag!=second_tag);
    Json cache_trace=Json::array();
    auto record=[&](const char* state,const std::string& id,const std::string& snapshot,const std::string& sent,
                   const cx::http::Response& out,unsigned code,const cx::http::Response* selected){
        assert(out.status==code);
        auto tag=out.headers.first("ETag"),cache=out.headers.first("Cache-Control");
        if(selected){
            assert(tag&&*tag==tag_of(*selected)&&cache==policy);
            if(code==304)assert(out.body.empty());else assert(bytes(out)==bytes(*selected));
        }else assert(!tag&&cache=="no-store");
        cache_trace.push_back({{"state",state},{"id",id},{"snapshot",snapshot},{"sent",sent},{"status",out.status},
            {"etag",tag?Json(std::string(*tag)):Json(nullptr)},{"cache",cache?Json(std::string(*cache)):Json(nullptr)},{"bodyBytes",out.body.size()}});
    };
    record("retained-pin",active_c,"S1",first_tag,scoped(active_c,"S1",first_tag),304,&first_pin);
    record("different-source",blocked,"S1",first_tag,scoped(blocked,"S1",first_tag),200,&other_pin);
    record("different-snapshot",active_c,"S2",first_tag,scoped(active_c,"S2",first_tag),200,&second_pin);
    record("second-pin",active_c,"S2",second_tag,scoped(active_c,"S2",second_tag),304,&second_pin);
    record("unpinned-no-validator",active_c,"",second_tag,scoped(active_c,"",second_tag),200,nullptr);
    record("malformed",active_c,"S1","invalid",scoped(active_c,"S1","invalid"),400,nullptr);
    record("absent-snapshot",active_c,"missing",first_tag,scoped(active_c,"missing",first_tag),404,nullptr);
    trace("cache-controls",cache_trace);
    auto latest=client.send(cx::api::TestRequest("GET","/api/v1/sources"));assert(latest&&latest->response.status==200);
    auto fresh=Json::parse(bytes(latest->response));assert(fresh.at("snapshotId")=="S2"&&fresh.at("items").size()==5);trace("S2-current",fresh);
    for(const auto& id:{blocked,active_c}){
        auto old_d=old->source_detail(id);auto current=client.send(cx::api::TestRequest("GET",path(id)));
        assert(old_d&&old_d->status==200&&current&&current->response.status==200);
        auto before=Json::parse(old_d->json),after=Json::parse(bytes(current->response));
        if(id==blocked)assert(before.at("item")==after.at("item"));
        else assert(before.at("item").at("provenance").at("checkpoint")!=after.at("item").at("provenance").at("checkpoint"));
        trace("S2-exact-retained-or-updated",after);
    }
    std::string aa;for(const auto& item:fresh.at("items"))if(item.at("coverage").at("provider")=="fixture-aa")aa=item.at("coverage").at("sourceId");
    assert(!aa.empty());auto absent=client.send(cx::api::TestRequest("GET",path(aa)).query("snapshot","S1"));
    assert(absent&&absent->response.status==404);auto error=Json::parse(bytes(absent->response));assert(error.at("code")=="source-not-declared");trace("S1-not-declared",error);
    auto stale=client.send(cx::api::TestRequest("GET","/api/v1/sources").query("snapshot","S2").query("limit","2").query("cursor",cursor));
    auto limit=client.send(cx::api::TestRequest("GET","/api/v1/sources").query("snapshot","S1").query("limit","1").query("cursor",cursor));
    auto unpinned=client.send(cx::api::TestRequest("GET","/api/v1/sources").query("limit","2").query("cursor",cursor));
    auto malformed=client.send(cx::api::TestRequest("GET","/api/v1/sources/%GG"));
    auto missing=client.send(cx::api::TestRequest("GET","/api/v1/sources").query("snapshot","missing"));
    assert(stale&&stale->response.status==409&&limit&&limit->response.status==409&&unpinned&&unpinned->response.status==400);
    assert(malformed&&malformed->response.status==400&&missing&&missing->response.status==404);
    trace("status-controls",Json{{"stale",stale->response.status},{"limit",limit->response.status},{"no-pin",unpinned->response.status},{"malformed",malformed->response.status},{"missing-snapshot",missing->response.status}});
}
