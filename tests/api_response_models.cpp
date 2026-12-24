// SPDX-License-Identifier: Apache-2.0
#include <cx/api/response_models.hpp>
#include <cx/api/openapi.hpp>

#include <cassert>
#include <utility>

namespace {

void response_metadata_test() {
    cx::api::RouteSpec route;
    cx::api::success_response_model<int>(route);
    assert(route.responses.size() == 1);
    assert(route.responses[0].status == 200);
    assert(route.responses[0].body);
    assert(route.responses[0].body->media_type == "application/json");
    assert(route.responses[0].body->required);

    cx::api::created_response_model<int>(route);
    assert(route.responses.size() == 2);
    assert(route.responses[1].status == 201);
    assert(route.responses[1].description == "Created");

    cx::api::response_model<int>(route, 201, "Created", "application/vnd.example+json");
    assert(route.responses[1].additional_bodies.size() == 1);
    cx::api::response_model<int>(route, 201, "Created", "application/vnd.example+json");
    assert(route.responses[1].additional_bodies.size() == 1);
    assert(route.responses[1].additional_bodies[0].media_type == "application/vnd.example+json");
    cx::api::response_model<int>(route, 202, "Accepted");
    assert(route.responses[2].status == 202);
}

void local_response_and_schema_test() {
    cx::api::App app;
    cx::api::RouteSpec route;
    route.method = "GET";
    route.path = "/answer";
    route.operation_id = "answer";
    auto added = cx::api::add_response_model<int>(app, std::move(route),
        [] { return 42; }, 201, "Created");
    assert(added);
    assert(app.routes().size() == 1);
    const auto& response = app.routes()[0].responses[0];
    assert(response.status == 201);
    assert(response.body && response.body->media_type == "application/json");

    cx::http::Request request{};
    request.method = "GET";
    request.target = "/answer";
    auto result = app.dispatch(request);
    assert(result.status == 201);

    auto document = cx::api::openapi_document(app, cx::api::OpenApiInfo{"Response models", "1.0"});
    (void)document;
}

} // namespace

int main() {
    response_metadata_test();
    local_response_and_schema_test();
}
