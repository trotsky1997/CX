// SPDX-License-Identifier: Apache-2.0
#include <cx/api/typed_response_negotiation.hpp>

#include <cassert>
#include <string>
#include <vector>

// Local dispatch exercises the same negotiation path used by the application.
void api_typed_response_negotiation_tests() {
    using namespace cx::api;
    App app;
    int json_calls = 0;
    int vendor_calls = 0;
    RouteSpec route;
    route.path = "/typed";
    route.operation_id = "typedResponse";
    std::vector<TypedResponseRepresentation> representations;
    representations.push_back(typed_response_representation<std::string>([&] {
        ++json_calls;
        return std::string("json");
    }));
    representations.push_back(typed_response_representation<int>(
        [&](const RequestContext&) {
            ++vendor_calls;
            return 42;
        }, "application/vnd.cx+json"));
    auto registered = add_typed_negotiated_response(
        app, std::move(route), std::move(representations), 201, "Created");
    assert(registered);

    auto request = [](std::string accept) {
        cx::http::Request req;
        req.method = "GET";
        req.target = "/typed";
        if (!accept.empty()) assert(req.headers.append("Accept", accept));
        return req;
    };

    const auto response_body=[](const auto& response) { return std::string(reinterpret_cast<const char*>(response.body.data()),response.body.size()); };
    auto first = app.dispatch(request("application/json"));
    assert(first.status == 201);
    assert(response_body(first) == "\"json\"");
    assert(json_calls == 1 && vendor_calls == 0);

    auto second = app.dispatch(request("application/vnd.cx+json"));
    assert(second.status == 201);
    assert(response_body(second) == "42");
    assert(json_calls == 1 && vendor_calls == 1);

    auto preferred = app.dispatch(request(
        "application/json;q=0.2, application/vnd.cx+json;q=0.9"));
    assert(preferred.status == 201 && response_body(preferred) == "42");
    assert(json_calls == 1 && vendor_calls == 2);

    auto unknown = app.dispatch(request("image/png"));
    assert(unknown.status == 406);
    assert(json_calls == 1 && vendor_calls == 2);

    auto default_response = app.dispatch(request(""));
    assert(default_response.status == 201);
    assert(response_body(default_response) == "\"json\"");
}

int main() { api_typed_response_negotiation_tests(); }
