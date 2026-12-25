// SPDX-License-Identifier: Apache-2.0
#include <cx/api/response_models.hpp>
#include <cassert>
#include <iostream>
int main() {
    cx::api::RouteSpec route;
    cx::api::response_model<int>(route, 200, "OK", "application/json");
    route.responses[0].headers.push_back({"Example", false, {}, "retained"});
    cx::api::response_model<bool>(route, 200, "Updated", "Application/JSON");
    assert(route.responses.size() == 1);
    assert(route.responses[0].body->schema.at("type").string() == "boolean");
    assert(route.responses[0].additional_bodies.empty());
    cx::api::response_model<int>(route, 200, "Updated", "application/vnd.example+json");
    cx::api::response_model<bool>(route, 200, "Updated", "APPLICATION/VND.EXAMPLE+JSON");
    assert(route.responses[0].additional_bodies.size() == 1);
    assert(route.responses[0].additional_bodies[0].schema.at("type").string() == "boolean");
    cx::api::response_model<int>(route, 200, "Updated", "text/plain;profile=One");
    cx::api::response_model<int>(route, 200, "Updated", "text/plain;profile=one");
    assert(route.responses[0].additional_bodies.size() == 3);
    assert(route.responses[0].description == "Updated");
    assert(route.responses[0].headers.size() == 1);
    assert(route.responses[0].headers[0].name == "Example");
    cx::api::created_response_model<int>(route);
    assert(route.responses.size() == 2 && route.responses[1].status == 201);
    std::cout << "PASS API response representation bare media type case identity\n";
}
