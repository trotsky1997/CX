// SPDX-License-Identifier: Apache-2.0
#include <cx/api/typed.hpp>
#include <cassert>
#include <iostream>
struct RequestModel {
    int quantity;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&RequestModel::quantity>("quantity").range(1,10));
    }
};
int main() {
    cx::api::RouteSpec route;
    route.path = "/items";
    route.responses.push_back({202, "Accepted", {}});
    cx::api::request_body_model<RequestModel>(route);
    assert(route.request_body && route.request_body->required);
    assert(route.request_body->media_type == "application/json");
    const auto& object = route.request_body->schema.as<cx::json::object>();
    assert(!object.at("additionalProperties").as<bool>());
    const auto& quantity = object.at("properties").as<cx::json::object>()
        .at("quantity").as<cx::json::object>();
    assert(quantity.at("type").string() == "integer");
    assert(quantity.contains("minimum") && quantity.contains("maximum"));
    cx::http::JsonOptions options;
    options.model.extra_fields = cx::model::extra::ignore;
    cx::api::request_body_model<RequestModel>(route, false, "application/vnd.example+json", options);
    assert(route.request_body && !route.request_body->required);
    assert(route.request_body->media_type == "application/vnd.example+json");
    assert(route.request_body->schema.as<cx::json::object>().at("additionalProperties").as<bool>());
    assert(route.path == "/items" && route.responses.size() == 1 && route.responses[0].status == 202);
    cx::api::request_body_model<std::string>(route);
    assert(route.request_body->required && route.request_body->media_type == "application/json");
    assert(route.request_body->schema.at("type").string() == "string");
    std::cout << "PASS API typed request body metadata schema and replacement\n";
}
