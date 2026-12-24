// SPDX-License-Identifier: Apache-2.0
#include <cx/api/app.hpp>
#include <cx/api/test_client.hpp>
#include <cx/api/documentation.hpp>
#include <cx/model.hpp>

#include <cstddef>
#include <exception>
#include <iostream>
#include <string>

namespace {
struct Greeting {
    std::string message;

    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Greeting::message>("message"));
    }
};

cx::http::Response greeting_response(const cx::api::RequestContext&) {
    const Greeting greeting{"Hello from cx-api"};
    const cx::json::value json = cx::json::object{{"message", greeting.message}};
    const auto body = cx::json::stringify(json);

    cx::http::Response response;
    response.status = 200;
    response.reason = "OK";
    if (!response.headers.append("Content-Type", "application/json")) {
        response.status = 500;
        response.reason = "Internal Server Error";
        return response;
    }
    for (unsigned char c : body) {
        response.body.push_back(static_cast<std::byte>(c));
    }
    return response;
}
} // namespace

int main() {
    try {
        cx::api::App app;
        cx::api::RouteSpec route;
        route.method = "GET";
        route.path = "/greeting";
        route.operation_id = "getGreeting";
        route.summary = "Get a greeting";
        route.responses.push_back(cx::api::ResponseSpec{
            200, "Greeting returned",
            cx::api::BodySpec{"application/json", cx::model::schema<Greeting>(), true}
        });
        if (!app.add(std::move(route), greeting_response)) {
            std::cerr << "Could not register greeting route\n";
            return 1;
        }
        if (!cx::api::expose_openapi(app, {"Greeting API", "1.0", "Local API example"})) {
            std::cerr << "Could not expose OpenAPI\n";
            return 1;
        }

        const cx::api::TestClient client(app);
        auto greeting = client.send(cx::api::TestRequest("GET", "/greeting"));
        if (!greeting || greeting->response.status != 200) {
            std::cerr << "Greeting request failed\n";
            return 1;
        }
        auto body = cx::api::TestClient::json(*greeting);
        if (!body || body->at("message").as<std::string>() != "Hello from cx-api") {
            std::cerr << "Unexpected greeting JSON\n";
            return 1;
        }

        auto documentation = client.send(cx::api::TestRequest("GET", "/openapi.json"));
        if (!documentation || documentation->response.status != 200) {
            std::cerr << "OpenAPI request failed\n";
            return 1;
        }
        auto document = cx::api::TestClient::json(*documentation);
        if (!document || document->at("openapi").as<std::string>() != "3.1.0" ||
            document->at("paths").at("/greeting").at("get").at("operationId").as<std::string>() != "getGreeting") {
            std::cerr << "Unexpected OpenAPI document\n";
            return 1;
        }

        std::cout << cx::json::stringify(*body) << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
