// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi.hpp>
#include <cassert>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace cx::api;
using cx::json::object;
int main() {
    RouteSpec route;
    route.path = "/items";
    route.operation_id = "items";
    route.responses.push_back({200,"OK",{}});
    const std::vector<RouteSpec> routes{route};
    OpenApiInfo info{"Example","1","Existing description"};
    assert(!openapi_document(routes, info).at("info").as<object>().contains("license"));
    info.license = OpenApiLicense{"Apache License 2.0","Apache-2.0"};
    auto doc = openapi_document(routes, info);
    const auto& license = doc.at("info").at("license");
    assert(license.at("name").string() == "Apache License 2.0");
    assert(license.at("identifier").string() == "Apache-2.0");
    assert(doc.at("info").at("description").string() == "Existing description");
    assert(doc.at("paths").at("/items").at("get").at("operationId").string() == "items");
    info.license = OpenApiLicense{"Internal documentation",""};
    auto only_name = openapi_document(routes, info);
    assert(!only_name.at("info").at("license").as<object>().contains("identifier"));
    info.license = OpenApiLicense{"","MIT"};
    bool rejected = false;
    try { (void)openapi_document(routes, info); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    std::cout << "PASS OpenAPI document license name and identifier metadata\n";
}
