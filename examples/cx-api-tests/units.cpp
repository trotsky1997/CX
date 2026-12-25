// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <string>

namespace {

struct Message {
    std::string text;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Message::text>("text"));
    }
};

void configure(cx::api::App& app, int& calls) {
    cx::api::RouteSpec route;
    route.method="POST";
    route.path="/echo";
    route.operation_id="echo";
    CX_REQUIRE(cx::api::add_typed<Message,Message>(app,std::move(route),
        [&calls](Message input) { ++calls; return input; }));
    CX_REQUIRE(cx::api::expose_openapi(app,{"API with cx-test","1.0",{}}));
}

CX_TEST("api", "typed_message") {
    cx::api::App app;
    int calls=0;
    configure(app,calls);
    cx::api::TestClient client(app);
    cx::api::TestRequest request("POST","/echo");
    CX_REQUIRE(request.json(cx::json::object{{"text","hello"}}));
    auto result=client.send(request);
    CX_REQUIRE(result);
    CX_CHECK(result->response.status==200);
    auto decoded=cx::api::TestClient::json(*result);
    CX_REQUIRE(decoded);
    CX_CHECK(decoded->at("text").as<std::string>()=="hello");
    CX_CHECK(calls==1);
    std::cout<<"status:"<<result->response.status<<";text:"<<decoded->at("text").as<std::string>()<<";calls:"<<calls;
}

CX_TEST("api", "invalid_model") {
    cx::api::App app;
    int calls=0;
    configure(app,calls);
    cx::api::TestClient client(app);
    cx::api::TestRequest request("POST","/echo");
    CX_REQUIRE(request.json(cx::json::object{{"text",42}}));
    auto result=client.send(request);
    CX_REQUIRE(result);
    CX_CHECK(result->response.status==422);
    auto problem=cx::api::TestClient::json(*result);
    CX_REQUIRE(problem);
    CX_CHECK(problem->at("status").integer()==422);
    CX_CHECK(calls==0);
    std::cout<<"status:"<<result->response.status<<";problem:"<<problem->at("status").integer()<<";calls:"<<calls;
}

CX_TEST("api", "exposed_openapi") {
    cx::api::App app;
    int calls=0;
    configure(app,calls);
    cx::api::TestClient client(app);
    auto result=client.send(cx::api::TestRequest("GET","/openapi.json"));
    CX_REQUIRE(result);
    CX_CHECK(result->response.status==200);
    auto doc=cx::api::TestClient::json(*result);
    CX_REQUIRE(doc);
    const auto& op=doc->at("paths").at("/echo").at("post");
    CX_CHECK(op.at("operationId").as<std::string>()=="echo");
    CX_CHECK(op.at("requestBody").at("content").as<cx::json::object>().contains("application/json"));
    CX_CHECK(calls==0);
    const auto& media=op.at("requestBody").at("content").as<cx::json::object>();
    std::cout<<"status:"<<result->response.status<<";operation:"<<op.at("operationId").as<std::string>()
             <<";media:"<<media.contains("application/json")<<";calls:"<<calls;
}

} // namespace

int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
