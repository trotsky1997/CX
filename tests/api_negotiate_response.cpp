// SPDX-License-Identifier: Apache-2.0
#include <cx/api/negotiate_response.hpp>

#include <cassert>
#include <string>
#include <utility>
#include <vector>

namespace {

cx::http::Request request(std::string accept) {
    cx::http::Request value;
    value.method = "GET";
    value.target = "/render";
    value.headers.set("Accept", accept);
    return value;
}

void selects_only_the_matching_owned_handler_and_sets_metadata() {
    cx::api::App app;
    int json_calls = 0;
    int text_calls = 0;
    cx::api::RouteSpec route;
    route.method = "GET";
    route.path = "/render";
    std::vector<cx::api::NegotiatedResponseRepresentation> representations;
    representations.push_back({{"application/json", cx::json::value{}, false}, [&](const cx::api::RequestContext&) {
        ++json_calls;
        cx::http::Response response;
        response.status = 201;
        response.body = "json";
        return response;
    }});
    representations.push_back({{"text/plain", cx::json::value{}, false}, [&](const cx::api::RequestContext&) {
        ++text_calls;
        cx::http::Response response;
        response.status = 202;
        response.body = "plain";
        return response;
    }});
    assert(cx::api::add_negotiated_response(app, std::move(route), std::move(representations)));

    auto response = app.dispatch(request("text/plain"));
    assert(response.status == 202);
    assert(response.body == "plain");
    assert(response.headers.first("Content-Type") == "text/plain");
    assert(response.headers.first("Vary") == "Accept");
    assert(json_calls == 0);
    assert(text_calls == 1);
    assert(app.routes().size() == 1);
    assert(app.routes()[0].responses.size() == 1);
    assert(app.routes()[0].responses[0].body->media_type == "application/json");
    assert(app.routes()[0].responses[0].additional_bodies.size() == 1);
    assert(app.routes()[0].responses[0].additional_bodies[0].media_type == "text/plain");
}

void unmatched_accept_returns_406_without_calling_a_handler() {
    cx::api::App app;
    int calls = 0;
    cx::api::RouteSpec route;
    route.method = "GET";
    route.path = "/render";
    std::vector<cx::api::NegotiatedResponseRepresentation> representations;
    representations.push_back({{"application/json", cx::json::value{}, false}, [&](const cx::api::RequestContext&) {
        ++calls;
        return cx::http::Response{};
    }});
    assert(cx::api::add_negotiated_response(app, std::move(route), std::move(representations)));

    auto response = app.dispatch(request("image/png"));
    assert(response.status == 406);
    assert(response.headers.first("Vary") == "Accept");
    assert(calls == 0);
}

void preexisting_vary_is_preserved() {
    cx::api::App app;
    cx::api::RouteSpec route;
    route.method = "GET";
    route.path = "/render";
    std::vector<cx::api::NegotiatedResponseRepresentation> representations;
    representations.push_back({{"application/json", cx::json::value{}, false}, [](const cx::api::RequestContext&) {
        cx::http::Response response;
        response.headers.set("Vary", "Origin");
        return response;
    }});
    assert(cx::api::add_negotiated_response(app, std::move(route), std::move(representations)));
    auto response = app.dispatch(request("application/json"));
    assert(response.headers.first("Vary") == "Origin, Accept");
}

} // namespace

int main() {
    selects_only_the_matching_owned_handler_and_sets_metadata();
    unmatched_accept_returns_406_without_calling_a_handler();
    preexisting_vary_is_preserved();
}
