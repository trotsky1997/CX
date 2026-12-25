// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi.hpp>
#include <cassert>
#include <iostream>
#include <vector>
using namespace cx::api;
using cx::json::object;
using cx::json::array;
int main() {
    RouteSpec prior;
    prior.path = "/items/{id}";
    prior.operation_id = "prior";
    prior.deprecated = true;
    prior.parameters = {
        {"id", ParameterLocation::path, false, object{{"type","integer"}}, "Legacy ID", true},
        {"name", ParameterLocation::query, false, object{{"type","string"}}, "Name", false}
    };
    prior.responses.push_back({200,"OK",{}});
    RouteSpec current;
    current.path = "/current";
    current.operation_id = "current";
    current.responses.push_back({200,"OK",{}});
    RouteSpec hidden = prior;
    hidden.path = "/hidden";
    hidden.operation_id = "hidden";
    hidden.include_in_schema = false;
    const std::vector<RouteSpec> routes{prior,current,hidden};
    auto doc = openapi_document(routes, OpenApiInfo{"Lifecycle","1"});
    const auto& paths = doc.at("paths").as<object>();
    const auto& old = paths.at("/items/{id}").at("get");
    assert(old.at("deprecated").as<bool>());
    const auto& params = old.at("parameters").as<array>();
    assert(params[0].at("deprecated").as<bool>());
    assert(params[0].at("required").as<bool>());
    assert(params[0].at("description").string() == "Legacy ID");
    assert(!params[1].as<object>().contains("deprecated"));
    assert(!paths.at("/current").at("get").as<object>().contains("deprecated"));
    assert(!paths.contains("/hidden"));
    assert(routes[0].deprecated && routes[0].parameters[0].deprecated);
    std::cout << "PASS OpenAPI explicit deprecated operation and parameter metadata\n";
}
