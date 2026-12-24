// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi_path_parameters.hpp>
#include <cx/api/openapi.hpp>

#include <cassert>
#include <stdexcept>

int main() {
    using namespace cx::api;

    RouteSpec route;
    route.method = "GET";
    route.path = "/users/{user_id}/posts/{post_id}";
    route.operation_id = "get_post";
    route.parameters = {
        {"post_id", ParameterLocation::path, false,
         cx::json::object{{"type", "integer"}, {"format", "int64"}}, "Post id"},
        {"user_id", ParameterLocation::path, false,
         cx::json::object{{"type", "string"}}, "User id"}
    };
    route.responses.push_back(ResponseSpec{200, "OK"});

    const auto parameters = openapi_path_parameters(route);
    assert(parameters.size() == 2);
    assert(parameters[0].name == "user_id" && parameters[0].required);
    assert(parameters[1].name == "post_id" && parameters[1].required);
    assert(parameters[1].schema.at("type").as<std::string>() == "integer");
    assert(parameters[1].schema.at("format").as<std::string>() == "int64");

    RouteSpec missing = route;
    missing.parameters.pop_back();
    bool rejected = false;
    try { (void)openapi_path_parameters(missing); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);

    RouteSpec duplicate = route;
    duplicate.path = "/users/{id}/{id}";
    duplicate.parameters = {{"id", ParameterLocation::path, true, cx::json::object{}, {}}};
    rejected = false;
    try { (void)openapi_path_parameters(duplicate); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);

    RouteSpec mismatch = route;
    mismatch.parameters[0].name = "other";
    rejected = false;
    try { (void)openapi_path_parameters(mismatch); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}
