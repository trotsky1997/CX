// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi.hpp>
#include <cassert>
#include <iostream>
#include <vector>
using namespace cx::api;
using cx::json::object;
int main() {
    RouteSpec route;
    route.path = "/items";
    route.operation_id = "items";
    route.summary = "List items";
    route.responses.push_back({200,"OK",{}});
    const std::vector<RouteSpec> routes{route};
    OpenApiInfo info{"Example","1","Detailed description"};
    auto empty = openapi_document(routes, info);
    assert(!empty.at("info").as<object>().contains("summary"));
    assert(!empty.at("info").as<object>().contains("termsOfService"));
    info.summary = "Short API summary";
    info.terms_of_service = "https://example.invalid/terms";
    auto doc = openapi_document(routes, info);
    assert(doc.at("info").at("summary").string() == "Short API summary");
    assert(doc.at("info").at("termsOfService").string() == "https://example.invalid/terms");
    assert(doc.at("info").at("description").string() == "Detailed description");
    assert(doc.at("paths").at("/items").at("get").at("summary").string() == "List items");
    info.summary.clear();
    auto only_terms = openapi_document(routes, info);
    assert(!only_terms.at("info").as<object>().contains("summary"));
    assert(only_terms.at("info").as<object>().contains("termsOfService"));
    std::cout << "PASS OpenAPI info summary and terms metadata independent of route summary\n";
}
