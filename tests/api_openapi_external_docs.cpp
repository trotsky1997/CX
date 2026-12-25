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
    route.tags = {"items"};
    route.responses.push_back({200,"OK",{}});
    route.external_docs = OpenApiExternalDocs{"https://example.invalid/items","Item docs"};
    std::vector<RouteSpec> routes{route};
    OpenApiInfo info{"Example","1"};
    info.external_docs = OpenApiExternalDocs{"https://example.invalid/guide","Guide"};
    info.tags = {{"items","Item operations",OpenApiExternalDocs{"https://example.invalid/tag",""}}};
    auto document = openapi_document(routes, info);
    assert(document.at("externalDocs").at("url").string() == "https://example.invalid/guide");
    assert(document.at("externalDocs").at("description").string() == "Guide");
    const auto& operation = document.at("paths").at("/items").at("get");
    assert(operation.at("externalDocs").at("description").string() == "Item docs");
    const auto& tag = document.at("tags").as<array>()[0].at("externalDocs");
    assert(tag.at("url").string() == "https://example.invalid/tag");
    assert(!tag.as<object>().contains("description"));
    info.external_docs.reset();
    routes[0].external_docs.reset();
    info.tags[0].external_docs.reset();
    auto minimal = openapi_document(routes, info);
    assert(!minimal.as<object>().contains("externalDocs"));
    assert(!minimal.at("paths").at("/items").at("get").as<object>().contains("externalDocs"));
    assert(!minimal.at("tags").as<array>()[0].as<object>().contains("externalDocs"));
    info.external_docs = OpenApiExternalDocs{"","No URL"};
    bool rejected = false;
    try { (void)openapi_document(routes, info); }
    catch(const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    std::cout << "PASS OpenAPI documentation link metadata scopes and omission\n";
}
