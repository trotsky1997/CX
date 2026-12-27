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
std::string bytes(const cx::http::Response& response){
    std::string text;for(auto b:response.body)text.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));return text;
}
void trace(const char* state,const Json& value){std::cout<<Json{{"state",state},{"value",value}}.dump()<<'\n';}
std::string path(const std::string& id){
    cx::http::QueryOptions options;options.plus_as_space=false;
    auto segment=cx::http::encode_component_bytes(id,options);assert(segment);
    return "/api/v1/packages/"+*segment;
}
}
int main(int argc,char** argv){
    assert(argc==2);const std::filesystem::path file=argv[1];
    auto s1=SqliteSnapshotReader::open(file,"local","S1");auto s2=SqliteSnapshotReader::open(file,"local","S2");
    auto s3=SqliteSnapshotReader::open(file,"local");assert(s1&&s2&&s3);
    PackageQuery q;
    auto first=s1->packages(q);auto second=s2->packages(q);assert(first&&second);
    const auto a=Json::parse(first->json),b=Json::parse(second->json);
    std::map<std::string,Json> by_provider;
    for(const auto& item:b.at("items"))by_provider[item.at("coordinate").at("provider")]=item;
    assert(by_provider.size()==4);
    const auto c=by_provider.at("fixture-c").at("packageId").get<std::string>();
    const auto aa=by_provider.at("fixture-aa").at("packageId").get<std::string>();
    assert(c!=aa&&c.find('%')!=std::string::npos);
    cx::api::App app;assert(add_sqlite_catalog_current_route(app,file,"local"));cx::api::TestClient client(app);
    for(const auto& item:a.at("items")){
        const auto id=item.at("packageId").get<std::string>();
        auto actual=s1->package_detail(id);assert(actual&&actual->status==200);
        auto response=client.send(cx::api::TestRequest("GET",path(id)).query("snapshot","S1"));
        assert(response&&response->response.status==200&&bytes(response->response)==actual->json);
        auto body=Json::parse(actual->json);
        assert(body.at("snapshotId")=="S1"&&body.at("kind")=="package-detail"&&body.at("item")==item);
        trace("S1-exact",body);
    }
    for(const auto& [provider,item]:by_provider){
        auto response=client.send(cx::api::TestRequest("GET",path(item.at("packageId").get<std::string>())).query("snapshot","S2"));
        assert(response&&response->response.status==200);
        auto body=Json::parse(bytes(response->response));
        assert(body.at("snapshotId")=="S2"&&body.at("item")==item);
        trace("S2-exact",body);
    }
    auto partial=client.send(cx::api::TestRequest("GET",path(c)).query("snapshot","S3"));
    assert(partial&&partial->response.status==422);
    const auto incomplete=Json::parse(bytes(partial->response));
    assert(incomplete.at("snapshotId")=="S3"&&incomplete.at("code")=="package-coverage-unknown");
    trace("S3-partial-retained-not-observed",incomplete);
    auto current=client.send(cx::api::TestRequest("GET",path(c)));
    assert(current&&current->response.status==404);
    auto absent=Json::parse(bytes(current->response));assert(absent.at("snapshotId")=="S4"&&absent.at("code")=="package-not-observed");
    trace("S4-known-scope-not-observed",absent);
    auto future=s1->package_detail(aa);assert(future&&future->status==422);
    auto unknown=client.send(cx::api::TestRequest("GET",path(aa)).query("snapshot","S1"));
    assert(unknown&&unknown->response.status==422&&bytes(unknown->response)==future->json);
    trace("S1-unrepresented-identity",Json::parse(future->json));
    auto fresh=client.send(cx::api::TestRequest("GET",path(aa)));
    assert(fresh&&fresh->response.status==200);
    trace("S4-independent-active",Json::parse(bytes(fresh->response)));
    auto missing=client.send(cx::api::TestRequest("GET",path(c)).query("snapshot","missing"));
    assert(missing&&missing->response.status==404&&Json::parse(bytes(missing->response)).at("code")=="snapshot-not-found");
    auto malformed=client.send(cx::api::TestRequest("GET","/api/v1/packages/%GG"));
    assert(malformed&&malformed->response.status==400);
    auto filter=client.send(cx::api::TestRequest("GET",path(c)).query("name","fmt"));
    assert(filter&&filter->response.status==400);
    trace("status-controls",Json{{"missing-snapshot",missing->response.status},{"malformed",malformed->response.status},{"unsupported-parameter",filter->response.status}});
}
