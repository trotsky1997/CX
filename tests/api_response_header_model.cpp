// SPDX-License-Identifier: Apache-2.0
#include <cx/api/response_models.hpp>
#include <cassert>
#include <iostream>
int main() {
    cx::api::RouteSpec route;
    assert(!cx::api::response_header_model<int>(route, 200, "Count"));
    assert(route.responses.empty());
    cx::api::success_response_model<int>(route);
    cx::api::no_content_response(route);
    assert(cx::api::response_header_model<int>(route, 200, "Count", true, "Item count"));
    assert(cx::api::response_header_model<bool>(route, 200, "Ready"));
    assert(cx::api::response_header_model<std::string>(route, 200, "COUNT", false, "Text count"));
    assert(route.responses.size() == 2);
    const auto& success = route.responses[0];
    assert(success.body && success.headers.size() == 2);
    assert(success.headers[0].name == "COUNT" && !success.headers[0].required);
    assert(success.headers[0].description == "Text count");
    assert(success.headers[0].schema.at("type").string() == "string");
    assert(success.headers[1].name == "Ready" && success.headers[1].schema.at("type").string() == "boolean");
    assert(cx::api::response_header_model<int>(route, 204, "Count"));
    assert(!route.responses[1].body && route.responses[1].headers.size() == 1);
    assert(!cx::api::response_header_model<int>(route, 201, "Count"));
    assert(route.responses.size() == 2 && route.responses[0].headers.size() == 2);
    std::cout << "PASS API response header model status and name identity\n";
}
