// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_local.hpp"
#include "catalog_http_local_data.hpp"
#include "catalog_http_local_fixture.hpp"
#include <cx/api/test_client.hpp>
#include <cassert>
using namespace cx_index_local;
namespace {
std::string body(const cx::http::Response& response){
    std::string text;for(auto c:response.body)text.push_back(static_cast<char>(std::to_integer<unsigned char>(c)));
    return text;
}
}
int main(){
    PublisherFixture fixture;
    fixture.publish("first","1");
    const auto root=fixture.root();
    const auto snapshot=read_local_publication_snapshot(root);
    assert(snapshot&&snapshot->id=="first");
    cx::api::App app;assert(add_local_catalog_read_routes(app,root));
    cx::api::TestClient client(app);
    auto first=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/current"));
    assert(first&&first->response.status==200&&body(first->response)==snapshot->current_json);
    const auto current=cx::api::TestClient::json(*first);
    assert(current&&current->at("snapshotId").string()=="first"&&current->at("item").at("publishedAt").is<std::nullptr_t>());
    assert(current->at("coverage").at("status").string()=="unknown");
    auto tag=first->response.headers.first("ETag");assert(tag);
    auto unchanged=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/current").header("If-None-Match",std::string(*tag)));
    assert(unchanged&&unchanged->response.status==304&&unchanged->response.body.empty());
    fixture.publish("second","2");
    auto changed=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/current").header("If-None-Match",std::string(*tag)));
    assert(changed&&changed->response.status==200);
    const auto changed_json=cx::api::TestClient::json(*changed);
    assert(changed_json&&changed_json->at("snapshotId").string()=="second");
    auto pinned=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/first/manifest"));
    assert(pinned&&pinned->response.status==200&&body(pinned->response)==snapshot->manifest_json);
    const auto pinned_json=cx::api::TestClient::json(*pinned);
    assert(pinned_json&&pinned_json->at("manifest").at("metadataOnly").as<bool>()&&
           !pinned_json->at("manifest").at("consumptionAllowed").as<bool>());
    auto absent=client.send(cx::api::TestRequest("GET","/api/v1/snapshots/absent/manifest"));
    assert(absent&&absent->response.status==404);
    const auto error=cx::api::TestClient::json(*absent);
    assert(error&&error->at("code").string()=="snapshot-not-found");
}
