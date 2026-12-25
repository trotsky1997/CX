// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi.hpp>
#include <cassert>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace cx::api;
using cx::json::object;
using cx::json::array;
int main() {
    RouteSpec route;
    route.path = "/items";
    route.operation_id = "items";
    route.tags = {"items", "undeclared"};
    route.responses.push_back({200,"OK",{}});
    const std::vector<RouteSpec> routes{route};
    OpenApiInfo info{"Example","1"};
    info.tags = {{"items","Item operations"},{"other",""}};
    auto document = openapi_document(routes, info);
    const auto& tags = document.at("tags").as<array>();
    assert(tags.size() == 2);
    assert(tags[0].at("name").string() == "items");
    assert(tags[0].at("description").string() == "Item operations");
    assert(tags[1].at("name").string() == "other");
    assert(!tags[1].as<object>().contains("description"));
    const auto& operation = document.at("paths").at("/items").at("get");
    assert(operation.at("tags").as<array>().size() == 2);
    assert(operation.at("tags").as<array>()[1].string() == "undeclared");
    assert(!openapi_document(routes, OpenApiInfo{"Example","1"}).as<object>().contains("tags"));
    for (const auto& bad : std::vector<std::vector<OpenApiTag>>{{{"",""}},{{"items",""},{"items","again"}}}) {
        info.tags = bad;
        bool rejected = false;
        try { (void)openapi_document(routes, info); }
        catch (const std::invalid_argument&) { rejected = true; }
        assert(rejected);
    }
    std::cout << "PASS OpenAPI document top-level tag descriptions and display order\n";
}
