// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi_client.hpp>

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {
void check(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "Failure: " << message << '\n';
        std::exit(1);
    }
}
void contains(const std::string& source, std::string_view fragment) {
    check(source.find(fragment) != std::string::npos, fragment);
}
void excludes(const std::string& source, std::string_view fragment) {
    check(source.find(fragment) == std::string::npos, fragment);
}

cx::api::RouteSpec route(std::string method, std::string path, std::string id) {
    cx::api::RouteSpec r;
    r.method = std::move(method);
    r.path = std::move(path);
    r.operation_id = std::move(id);
    return r;
}
cx::api::ParameterSpec param(std::string name, cx::api::ParameterLocation location, bool required) {
    cx::api::ParameterSpec p;
    p.name = std::move(name);
    p.location = location;
    p.required = required;
    return p;
}
void expect_error(const cx::api::RouteSpec& r, std::string_view detail) {
    std::vector<cx::api::RouteSpec> routes{r};
    auto result = cx::api::openapi_client_source(routes);
    check(!result, "expected generation failure");
    contains(result.error().detail, detail);
}
} // namespace

int main() {
    using namespace cx::api;
    auto get = route("GET", "/items/{id}", "get-item");
    get.parameters = {
        param("id", ParameterLocation::path, true),
        param("search term", ParameterLocation::query, false),
        param("X-Trace", ParameterLocation::header, true)
    };
    ResponseSpec response;
    response.status = 200;
    response.body = BodySpec{};
    BodySpec alternative;
    alternative.media_type = "application/problem+json";
    response.additional_bodies.push_back(alternative);
    get.responses.push_back(response);

    auto post = route("POST", "/items", "get_item");
    post.request_body = BodySpec{};
    post.request_body->required = true;
    auto put = route("PUT", "/items/{id}", "class");
    put.parameters.push_back(param("id", ParameterLocation::path, true));
    put.request_body = BodySpec{};
    put.request_body->media_type = "application/vnd.example+json";
    auto del = route("DELETE", "/items/{id}", "123 delete");
    del.parameters.push_back(param("id", ParameterLocation::path, true));
    auto hidden = route("PATCH", "/hidden", "hidden");
    hidden.include_in_schema = false;
    std::vector<RouteSpec> routes{get, post, put, del, hidden};
    auto generated = openapi_client_source(routes);
    check(generated.has_value(), "generate supported routes");
    const auto& source = generated->header;
    contains(source, "auto opget_item(");
    contains(source, "auto opget_item_2(");
    contains(source, "auto opclass(");
    contains(source, "auto op123_delete(");
    contains(source, "Scalar p0, std::optional<Scalar> p1, Scalar p2");
    contains(source, "req.target += \"/items/\";");
    contains(source, "req.target += detail::encode(*v0);");
    contains(source, "detail::query(req.target, \"search term\", *v1)");
    contains(source, "req.headers.set(\"X-Trace\", *v2)");
    contains(source, "req.method = \"GET\"");
    contains(source, "req.method = \"POST\"");
    contains(source, "req.method = \"PUT\"");
    contains(source, "req.method = \"DELETE\"");
    contains(source, "JsonBody body");
    contains(source, "std::optional<JsonBody> body");
    contains(source, "application/vnd.example+json");
    contains(source, "{200, \"application/json\"}");
    contains(source, "{200, \"application/problem+json\"}");
    contains(source, "cx::http::request(base_, std::move(req), options_)");
    contains(source, "if (c ==");
    excludes(source, "ophidden");

    auto unsupported = route("PATCH", "/items", "patch");
    expect_error(unsupported, "Unsupported HTTP method");
    unsupported = route("GET", "/items/{id}", "missing");
    expect_error(unsupported, "Missing path parameter");
    unsupported.parameters.push_back(param("id", ParameterLocation::path, false));
    expect_error(unsupported, "must be required");
    unsupported = route("GET", "/items", "cookie");
    unsupported.parameters.push_back(param("session", ParameterLocation::cookie, false));
    expect_error(unsupported, "Cookie parameters");
    unsupported = route("POST", "/items", "upload");
    unsupported.request_body = BodySpec{};
    unsupported.request_body->media_type = "multipart/form-data";
    expect_error(unsupported, "Unsupported request media type");
    unsupported = route("GET", "/items", "headers");
    unsupported.parameters = {param("X-A", ParameterLocation::header, true),
                              param("x-a", ParameterLocation::header, false)};
    expect_error(unsupported, "Duplicate parameter");
    unsupported = route("GET", "/items/{id", "brace");
    expect_error(unsupported, "Unmatched path brace");

    auto duplicate = get;
    std::vector<RouteSpec> duplicates{get, duplicate};
    auto rejected = openapi_client_source(duplicates);
    check(!rejected, "duplicate operation IDs rejected");
    contains(rejected.error().detail, "Duplicate operation ID");

    auto unusual = route("GET", "/quoted/\"value", "__a--b");
    auto escaped = openapi_client_source(std::span<const RouteSpec>(&unusual, 1));
    check(escaped.has_value(), "escape metadata");
    contains(escaped->header, "/quoted/\\\"value");
    contains(escaped->header, "auto op_a_b(");

    App app;
    auto added = app.add(route("GET", "/health", "health"),
        [](const RequestContext&) { return cx::http::Response{}; });
    check(added.has_value(), "register application handler");
    auto from_app = openapi_client_source(app);
    check(from_app.has_value(), "generate from App metadata");
    contains(from_app->header, "auto ophealth(");
    contains(from_app->header, "req.target += \"/health\"");
}
