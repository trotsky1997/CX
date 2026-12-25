// SPDX-License-Identifier: Apache-2.0
#include <cx/api/typed.hpp>
#include <cassert>
#include <iostream>
struct MetadataApplication {
    cx::api::RouteSpec recorded;
    template<class F>
    std::expected<void, cx::api::AppError> add(cx::api::RouteSpec spec, F&&) {
        recorded = std::move(spec);
        return {};
    }
};
int main() {
    MetadataApplication app;
    cx::api::RouteSpec route;
    cx::api::response_model<std::string>(route, 201, "Existing", "text/plain");
    cx::api::response_model<bool>(route, 201, "Existing", "Application/JSON");
    assert(cx::api::response_header_model<int>(route, 201, "Count"));
    bool called = false;
    assert((cx::api::add_typed<int, int>(app, route, [&](int input) {
        called = true; return input;
    }, 201)));
    assert(!called && app.recorded.request_body && app.recorded.request_body->required);
    const auto& response = app.recorded.responses[0];
    assert(response.status == 201 && response.description == "Existing");
    assert(response.body->media_type == "text/plain");
    assert(response.additional_bodies.size() == 1);
    assert(response.additional_bodies[0].media_type == "application/json");
    assert(response.additional_bodies[0].schema.at("type").string() == "integer");
    assert(response.headers.size() == 1 && response.headers[0].name == "Count");
    assert(app.recorded.responses.size() == 6);
    cx::api::RouteSpec fresh;
    assert((cx::api::add_typed<int, bool>(app, fresh, [](int) { return true; })));
    const auto& new_response = app.recorded.responses.back();
    assert(new_response.status == 200 && new_response.description == "Success");
    assert(new_response.body->schema.at("type").string() == "boolean");
    std::cout << "PASS typed route registration preserves existing response representations\n";
}
