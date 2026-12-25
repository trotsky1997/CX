// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_local.hpp"
#include <cx/api/test_client.hpp>
#include <nlohmann/json.hpp>
#include <cassert>
#include <iostream>
using namespace cx_index_local;
int main(int argc,char** argv){
    assert(argc==2);cx::api::App app;assert(add_sqlite_catalog_current_route(app,argv[1],"local"));cx::api::TestClient client(app);
    for(auto sid:{"S1","S2"}){
        auto r=client.send(cx::api::TestRequest("GET","/api/v1/suggestions").query("snapshot",sid).query("query","Fm"));
        assert(r&&r->response.status==200);std::string body;for(auto b:r->response.body)body+=char(std::to_integer<unsigned char>(b));
        std::cout<<nlohmann::json::parse(body).dump()<<'\n';
    }
    for(auto key:{"cursor","sort","name","target","bogus"}){
        auto r=client.send(cx::api::TestRequest("GET","/api/v1/suggestions").query(key,"x"));assert(r&&r->response.status==400);
    }
}
