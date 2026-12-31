// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_local.hpp"
#include "catalog_http_sqlite_data.hpp"
#include <cx/api/test_client.hpp>
#include <cx/http/query.hpp>
#include <cx/json_profile.hpp>
#include <cassert>
#include <iostream>
#include <set>
using Json=nlohmann::json;
using namespace cx_index_local;
namespace {
std::string bytes(const cx::http::Response& response){std::string t;for(auto b:response.body)t.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));return t;}
void trace(const char* state,const Json& value){std::cout<<Json{{"state",state},{"value",value}}.dump()<<'\n';}
std::string path(const std::string& id){
    cx::http::QueryOptions options;options.plus_as_space=false;auto segment=cx::http::encode_component_bytes(id,options);assert(segment);
    return "/api/v1/releases/"+*segment;
}
}
int main(int argc,char** argv){
    assert(argc==2);const std::filesystem::path file=argv[1];
    auto old=SqliteSnapshotReader::open(file,"local","S1");auto middle=SqliteSnapshotReader::open(file,"local","S2");
    auto current=SqliteSnapshotReader::open(file,"local");assert(old&&middle&&current);
    PackageQuery q;auto packages=old->packages(q);assert(packages);
    std::string c,a;const auto package_page=Json::parse(packages->json);
    for(const auto& item:package_page.at("items")){
        auto provider=item.at("coordinate").at("provider");
        if(provider=="fixture-c")c=item.at("packageId");else if(provider=="fixture-a")a=item.at("packageId");
    }
    assert(!c.empty()&&!a.empty()&&a!=c);
    cx::api::App app;assert(add_sqlite_catalog_current_route(app,file,"local"));cx::api::TestClient client(app);
    for(const auto& [snapshot,reader]:std::array<std::pair<const char*,SqliteSnapshotReader*>,3>{{{"S1",&*old},{"S2",&*middle},{"S3",&*current}}}){
        auto page=reader->releases(c,ReleaseQuery{});assert(page&&page->status==200);
        auto parsed=Json::parse(page->json);
        for(const auto& item:parsed.at("items")){
            auto id=item.at("releaseId").get<std::string>();auto detail=reader->release_detail(id);
            assert(detail&&detail->status==200);
            auto response=client.send(cx::api::TestRequest("GET",path(id)).query("snapshot",snapshot));
            assert(response&&response->response.status==200&&bytes(response->response)==detail->json);
            auto body=Json::parse(detail->json);
            assert(body.at("snapshotId")==snapshot&&body.at("kind")=="release-detail"&&body.at("item")==item);
            trace("exact-detail-page-agreement",body);
        }
    }
    const std::string special="C-variant/explicit%id";
    auto scoped=[&](const std::string& id,const std::string& snapshot,std::optional<std::string> ifnone=std::nullopt){
        cx::api::TestRequest request("GET",path(id));if(!snapshot.empty())request.query("snapshot",snapshot);
        if(ifnone)request.header("If-None-Match",*ifnone);
        auto result=client.send(std::move(request));assert(result);return result->response;
    };
    const std::string policy="private, max-age=0, must-revalidate";
    auto tag_of=[&](const cx::http::Response& response){
        assert(response.status==200);
        auto tag=response.headers.first("ETag");assert(tag&&tag->starts_with("W/")&&response.headers.first("Cache-Control")==policy);
        return std::string(*tag);
    };
    auto special_s1=scoped(special,"S1"),c1=scoped("C-r1","S1"),c2_s2=scoped("C-r2","S2"),c2_s3=scoped("C-r2","S3");
    const auto special_tag=tag_of(special_s1),c1_tag=tag_of(c1),c2s2_tag=tag_of(c2_s2),c2s3_tag=tag_of(c2_s3);
    assert(std::set<std::string>({special_tag,c1_tag,c2s2_tag,c2s3_tag}).size()==4);
    assert(Json::parse(bytes(special_s1)).at("item").at("releaseId")==special);
    Json cache_trace=Json::array();
    auto record=[&](const char* state,const std::string& id,const std::string& snapshot,const std::string& sent,
                   const cx::http::Response& out,unsigned code,const cx::http::Response* selected){
        assert(out.status==code);
        const auto tag=out.headers.first("ETag"),cache=out.headers.first("Cache-Control");
        if(selected){
            assert(tag&&*tag==tag_of(*selected)&&cache==policy);
            if(code==304)assert(out.body.empty());else assert(bytes(out)==bytes(*selected));
        }else assert(!tag&&cache=="no-store");
        cache_trace.push_back({{"state",state},{"id",id},{"path",path(id)},{"snapshot",snapshot},{"sent",sent},
            {"status",out.status},{"etag",tag?Json(std::string(*tag)):Json(nullptr)},
            {"cache",cache?Json(std::string(*cache)):Json(nullptr)},{"bodyBytes",out.body.size()}});
    };
    record("escaped-opaque-pin",special,"S1",special_tag,scoped(special,"S1",special_tag),304,&special_s1);
    record("other-variant-same-pin","C-r1","S1",special_tag,scoped("C-r1","S1",special_tag),200,&c1);
    record("other-snapshot-same-id","C-r2","S3",c2s2_tag,scoped("C-r2","S3",c2s2_tag),200,&c2_s3);
    record("newer-pin","C-r2","S3",c2s3_tag,scoped("C-r2","S3",c2s3_tag),304,&c2_s3);
    record("unpinned-no-validator","C-r2","",c2s3_tag,scoped("C-r2","",c2s3_tag),200,nullptr);
    record("retained-partial",special,"S2",special_tag,scoped(special,"S2",special_tag),422,nullptr);
    record("retained-complete",special,"S3",special_tag,scoped(special,"S3",special_tag),404,nullptr);
    record("malformed","C-r2","S3","invalid",scoped("C-r2","S3","invalid"),400,nullptr);
    trace("cache-controls",cache_trace);
    auto c2=client.send(cx::api::TestRequest("GET",path("C-r2")));assert(c2&&c2->response.status==200);
    assert(Json::parse(bytes(c2->response)).at("snapshotId")=="S3");
    auto independently=client.send(cx::api::TestRequest("GET",path("A-r1")));assert(independently&&independently->response.status==200);
    const auto independent=Json::parse(bytes(independently->response));
    assert(independent.at("item").at("packageId")==a);trace("independent-active",independent);
    auto partial=client.send(cx::api::TestRequest("GET",path("C-r1")).query("snapshot","S2"));
    auto absent=client.send(cx::api::TestRequest("GET",path("C-r1")));
    auto unknown=client.send(cx::api::TestRequest("GET",path("C-r2")).query("snapshot","S1"));
    assert(partial&&partial->response.status==422&&absent&&absent->response.status==404&&unknown&&unknown->response.status==422);
    auto p=Json::parse(bytes(partial->response)),x=Json::parse(bytes(absent->response)),u=Json::parse(bytes(unknown->response));
    assert(p.at("code")=="release-coverage-unknown"&&p.at("snapshotId")=="S2");
    assert(x.at("code")=="release-not-observed"&&x.at("snapshotId")=="S3");
    assert(u.at("code")=="release-coverage-unknown"&&u.at("snapshotId")=="S1");
    trace("retained-partial",p);trace("retained-complete-current",x);trace("unrepresented",u);
    auto missing=client.send(cx::api::TestRequest("GET",path("C-r2")).query("snapshot","missing"));
    auto malformed=client.send(cx::api::TestRequest("GET","/api/v1/releases/%GG"));
    auto bad=client.send(cx::api::TestRequest("GET",path("C-r2")).query("target","x64"));
    assert(missing&&missing->response.status==404&&malformed&&malformed->response.status==400&&bad&&bad->response.status==400);
    trace("status-controls",Json{{"missing-snapshot",missing->response.status},{"malformed",malformed->response.status},{"unexpected-parameter",bad->response.status}});
}
