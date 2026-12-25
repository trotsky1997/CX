// SPDX-License-Identifier: Apache-2.0
#include <cx/api/response_models.hpp>
#include <cassert>
#include <iostream>
int main() {
    cx::api::RouteSpec route;
    cx::api::created_response_model<int>(route);
    cx::api::no_content_response(route);
    assert(route.responses.size() == 2);
    assert(route.responses[1].status == 204);
    assert(route.responses[1].description == "No Content");
    assert(!route.responses[1].body && route.responses[1].additional_bodies.empty());
    route.responses[1].headers.push_back({"Example", false, {}, "retained"});
    cx::api::response_model<int>(route, 204, "Prior", "application/json");
    cx::api::response_model<bool>(route, 204, "Prior", "application/vnd.example+json");
    assert(route.responses[1].body && route.responses[1].additional_bodies.size() == 1);
    cx::api::no_content_response(route);
    cx::api::no_content_response(route);
    assert(route.responses.size() == 2);
    assert(!route.responses[1].body && route.responses[1].additional_bodies.empty());
    assert(route.responses[1].headers.size() == 1 && route.responses[1].headers[0].name == "Example");
    assert(route.responses[1].description == "No Content");
    assert(route.responses[0].status == 201 && route.responses[0].body);
    cx::api::declare_empty_response(route, 202, "Accepted without a body");
    assert(route.responses.size() == 3 && route.responses[2].status == 202);
    assert(!route.responses[2].body && route.responses[2].description == "Accepted without a body");
    std::cout << "PASS API empty response metadata replacement and preservation\n";
}
