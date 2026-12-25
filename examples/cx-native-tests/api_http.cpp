// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>

#include <iostream>
#include <optional>
#include <string>
#include <tuple>

namespace {

struct Item {
    int id;
    std::string name;

    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&Item::id>("id"),
            cx::model::field<&Item::name>("name"));
    }
};

CX_TEST("api_http", "response_model") {
    cx::api::App app;
    cx::api::RouteSpec route;
    route.method = "GET";
    route.path = "/item";
    route.operation_id = "getItem";
    CX_REQUIRE(cx::api::add_response_model<Item>(app, std::move(route), [] {
        return Item{7, "Notebook"};
    }));

    cx::api::TestClient client(app);
    auto result = client.send(cx::api::TestRequest("GET", "/item"));
    CX_REQUIRE(result);
    CX_CHECK(result->response.status == 200);
    auto body = cx::api::TestClient::json(*result);
    CX_REQUIRE(body);
    CX_CHECK(body->at("id").integer() == 7);
    CX_CHECK(body->at("name").as<std::string>() == "Notebook");
    std::cout << "status:" << result->response.status << ";body:" << cx::json::stringify(*body) << ";";
}

CX_TEST("api_http", "typed_body_and_invalid_model") {
    cx::api::App app;
    cx::api::RouteSpec route;
    route.method = "POST";
    route.path = "/items";
    route.operation_id = "createItem";
    int calls=0;
    CX_REQUIRE((cx::api::add_typed<Item, Item>(app, std::move(route),
        [&](Item item) { ++calls; return item; })));

    cx::api::TestClient client(app);
    cx::api::TestRequest valid("POST", "/items");
    CX_REQUIRE(valid.json(cx::json::object{{"id", 12}, {"name", "Pen"}}));
    auto result = client.send(valid);
    CX_REQUIRE(result);
    CX_CHECK(result->response.status == 200);
    auto body = cx::api::TestClient::json(*result);
    CX_REQUIRE(body);
    CX_CHECK(body->at("id").integer() == 12);
    CX_CHECK(body->at("name").as<std::string>() == "Pen");

    cx::api::TestRequest invalid("POST", "/items");
    CX_REQUIRE(invalid.json(cx::json::object{{"id", 12}, {"name", 42}}));
    auto rejected = client.send(invalid);
    CX_REQUIRE(rejected);
    CX_CHECK(rejected->response.status == 422);
    auto problem = cx::api::TestClient::json(*rejected);
    CX_REQUIRE(problem);
    CX_CHECK(problem->at("status").integer() == 422);
    CX_CHECK(calls==1);
    std::cout << "valid:" << result->response.status << ";body:" << cx::json::stringify(*body)
              << ";invalid:" << rejected->response.status << ";problem:" << problem->at("status").integer()
              << ";calls:" << calls << ";";
}

CX_TEST("api_http", "parameter_decoding") {
    cx::api::App app;
    cx::api::RouteSpec route;
    route.method = "GET";
    route.path = "/search";
    route.operation_id = "search";
    CX_REQUIRE(cx::api::add_parameters(app, std::move(route),
        std::tuple{cx::api::query<int>("limit"),
                   cx::api::query<std::string>("term"),
                   cx::api::header<std::optional<bool>>("X-Active")},
        [](int limit, std::string term, std::optional<bool> active) {
            Item item{limit, std::move(term)};
            if (active.value_or(false)) item.name += " active";
            auto response = cx::http::json_response(item);
            if (!response) return cx::api::internal_error_response();
            return std::move(*response);
        }));

    cx::api::TestClient client(app);
    cx::api::TestRequest request("GET", "/search");
    request.query("limit", "23").query("term", "red blue").header("X-Active", "true");
    auto result = client.send(request);
    CX_REQUIRE(result);
    CX_CHECK(result->response.status == 200);
    auto body = cx::api::TestClient::json(*result);
    CX_REQUIRE(body);
    CX_CHECK(body->at("id").integer() == 23);
    CX_CHECK(body->at("name").as<std::string>() == "red blue active");

    cx::api::TestRequest without_header("GET", "/search");
    without_header.query("limit", "1").query("term", "book");
    auto optional = client.send(without_header);
    CX_REQUIRE(optional);
    CX_CHECK(optional->response.status == 200);
    auto optional_body = cx::api::TestClient::json(*optional);
    CX_REQUIRE(optional_body);
    CX_CHECK(optional_body->at("name").as<std::string>() == "book");
    std::cout << "present:" << result->response.status << ";body:" << cx::json::stringify(*body)
              << ";absent:" << optional->response.status << ";optional-body:" << cx::json::stringify(*optional_body) << ";";
}

CX_TEST("api_http", "parameter_errors") {
    cx::api::App app;
    cx::api::RouteSpec route;
    route.path = "/count";
    route.operation_id = "count";
    int calls=0;
    CX_REQUIRE(cx::api::add_parameters(app, std::move(route),
        std::tuple{cx::api::query<int>("n")},
        [&](int n) {
            ++calls;
            auto response = cx::http::json_response(Item{n, "count"});
            if (!response) return cx::api::internal_error_response();
            return std::move(*response);
        }));

    cx::api::TestClient client(app);
    cx::api::TestRequest malformed("GET", "/count");
    malformed.query("n", "12x");
    auto invalid = client.send(malformed);
    CX_REQUIRE(invalid);
    CX_CHECK(invalid->response.status == 422);
    auto problem = cx::api::TestClient::json(*invalid);
    CX_REQUIRE(problem);
    CX_CHECK(problem->at("status").integer() == 422);

    cx::api::TestRequest duplicate("GET", "/count");
    duplicate.query("n", "1").query("n", "2");
    auto repeated = client.send(duplicate);
    CX_REQUIRE(repeated);
    CX_CHECK(repeated->response.status == 422);

    auto missing = client.send(cx::api::TestRequest("GET", "/count"));
    CX_REQUIRE(missing);
    CX_CHECK(missing->response.status == 422);
    CX_CHECK(calls==0);
    std::cout << "validation-statuses:" << invalid->response.status << "," << repeated->response.status
              << "," << missing->response.status << ";problem:" << problem->at("status").integer()
              << ";calls:" << calls << ";";
}

CX_TEST("api_http", "routing_and_methods") {
    cx::api::App app;
    cx::api::RouteSpec route;
    route.method = "GET";
    route.path = "/item";
    route.operation_id = "getItem";
    CX_REQUIRE(cx::api::add_response_model<Item>(app, std::move(route), [] {
        return Item{1, "Item"};
    }));

    cx::api::TestClient client(app);
    auto missing = client.send(cx::api::TestRequest("GET", "/missing"));
    CX_REQUIRE(missing);
    CX_CHECK(missing->response.status == 404);
    auto method = client.send(cx::api::TestRequest("POST", "/item"));
    CX_REQUIRE(method);
    CX_CHECK(method->response.status == 405);
    std::cout << "routing:" << missing->response.status << "," << method->response.status << ";";
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
