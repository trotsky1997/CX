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
    route.responses.push_back({200,"OK",{}});
    const std::vector<RouteSpec> routes{route};
    OpenApiInfo info{"Example","1","Existing description"};
    info.license = OpenApiLicense{"Example license",""};
    assert(!openapi_document(routes, info).at("info").as<object>().contains("contact"));
    info.contact = OpenApiContact{"Documentation team","docs@example.invalid","https://example.invalid/docs"};
    auto doc = openapi_document(routes, info);
    const auto& details = doc.at("info");
    const auto& contact = details.at("contact");
    assert(contact.at("name").string() == "Documentation team");
    assert(contact.at("email").string() == "docs@example.invalid");
    assert(contact.at("url").string() == "https://example.invalid/docs");
    assert(details.at("license").at("name").string() == "Example license");
    assert(details.at("description").string() == "Existing description");
    assert(doc.at("paths").at("/items").at("get").at("operationId").string() == "items");
    info.contact = OpenApiContact{"","docs@example.invalid",""};
    auto partial = openapi_document(routes, info);
    const auto& only = partial.at("info").at("contact").as<object>();
    assert(only.size() == 1 && only.at("email").string() == "docs@example.invalid");
    info.contact = OpenApiContact{};
    assert(!openapi_document(routes, info).at("info").as<object>().contains("contact"));
    std::cout << "PASS OpenAPI contact descriptive fields and omission metadata\n";
}
