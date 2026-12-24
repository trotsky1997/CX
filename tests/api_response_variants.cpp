// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>

#include <cassert>
#include <string>
#include <string_view>

using namespace cx::api;
namespace {

cx::http::Response body(std::string_view text) {
    cx::http::Response response;
    for(unsigned char ch:text) response.body.push_back(static_cast<std::byte>(ch));
    return response;
}

std::string text(const cx::http::Response& response) {
    std::string value;
    for(auto byte:response.body) value+=static_cast<char>(std::to_integer<unsigned char>(byte));
    return value;
}

RouteSpec route(std::string path,std::string id) {
    RouteSpec spec;
    spec.path=std::move(path);
    spec.operation_id=std::move(id);
    return spec;
}

void selections_and_documentation() {
    App app;
    int plain=0,json=0;
    assert(add_negotiated(app,route("/greeting","greeting"),{
        {BodySpec{"text/plain",cx::json::object{{"type","string"}},true},
            [&](const RequestContext&) {
                ++plain;
                auto response=body("hello");
                assert(response.headers.append("Vary","Origin"));
                return response;
            }},
        {BodySpec{"application/json",cx::json::object{{"type","object"}},true},
            [&](const RequestContext&) {
                ++json;
                return body(R"({"message":"hello"})");
            }}
    }));

    TestClient client(app);
    auto defaulted=client.send(TestRequest("GET","/greeting"));
    assert(defaulted && defaulted->response.status==200);
    assert(defaulted->response.headers.first("Content-Type")=="text/plain");
    assert(text(defaulted->response)=="hello");
    auto varying=defaulted->response.headers.all("Vary");
    assert(varying.size()==2 && varying[0]=="Origin" && varying[1]=="Accept");

    TestRequest explicit_json("GET","/greeting");
    explicit_json.header("Accept","text/plain;q=0.2").header("Accept","application/json;q=0.9");
    auto selected=client.send(explicit_json);
    assert(selected && selected->response.status==200);
    assert(selected->response.headers.first("Content-Type")=="application/json");
    auto decoded=TestClient::json(*selected);
    assert(decoded && decoded->at("message").as<std::string>()=="hello");

    TestRequest excluded("GET","/greeting");
    excluded.header("Accept","application/json;q=0, */*;q=0.5");
    auto fallback=client.send(excluded);
    assert(fallback && fallback->response.headers.first("Content-Type")=="text/plain");

    TestRequest unacceptable("GET","/greeting");
    unacceptable.header("Accept","image/png");
    auto no_match=client.send(unacceptable);
    assert(no_match && no_match->response.status==406);
    assert(no_match->response.headers.first("Content-Type")=="application/problem+json");
    assert(no_match->response.headers.first("Vary")=="Accept");

    TestRequest malformed("GET","/greeting");
    malformed.header("Accept","application/json;q=2");
    auto invalid=client.send(malformed);
    assert(invalid && invalid->response.status==400);
    assert(plain==2 && json==1);

    const auto doc=openapi_document(app,{"Negotiation","1.0",{}});
    const auto& responses=doc.at("paths").at("/greeting").at("get").at("responses");
    const auto& representations=responses.at("200").at("content").as<cx::json::object>();
    assert(representations.contains("text/plain") && representations.contains("application/json"));
    assert(responses.at("200").at("headers").as<cx::json::object>().contains("Vary"));
    assert(responses.as<cx::json::object>().contains("406"));
    assert(!doc.at("components").at("schemas").as<cx::json::object>().empty());
}

void declaration_failures() {
    App app;
    auto simple=[](const RequestContext&) { return body("value"); };
    const auto schema=cx::json::object{{"type","string"}};
    auto duplicated=add_negotiated(app,route("/duplicate","duplicate"),{
        {BodySpec{"text/plain",schema,true},simple},
        {BodySpec{"TEXT/PLAIN",schema,true},simple}});
    assert(!duplicated && app.routes().empty());
    auto wildcard=add_negotiated(app,route("/wild","wild"),{
        {BodySpec{"text/*",schema,true},simple}});
    assert(!wildcard && app.routes().empty());
    assert(!add_negotiated(app,route("/empty","empty"),{}));
}

} // namespace

int main() {
    selections_and_documentation();
    declaration_failures();
}
