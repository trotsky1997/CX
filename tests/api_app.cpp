// SPDX-License-Identifier: Apache-2.0
#include <cx/api/app.hpp>

#include <cassert>
#include <cstddef>
#include <string>
#include <string_view>

namespace {
using namespace cx::api;

cx::http::Response text(unsigned status, std::string_view value) {
    cx::http::Response response;
    response.status = status;
    response.reason = std::string(cx::http::default_reason_phrase(status));
    for (unsigned char c : value) response.body.push_back(static_cast<std::byte>(c));
    return response;
}

std::string body_text(const cx::http::Response& response) {
    std::string out;
    for (auto c : response.body) out.push_back(static_cast<char>(std::to_integer<unsigned char>(c)));
    return out;
}

RouteSpec item_route() {
    RouteSpec spec;
    spec.path = "/items/{id}";
    spec.operation_id = "getItem";
    spec.parameters.push_back({"id", ParameterLocation::path, true, {}, "Item ID"});
    spec.responses.push_back({200, "Item", std::nullopt});
    return spec;
}

void test_dispatch() {
    App app;
    auto added = app.add(item_route(), [](const RequestContext& ctx) {
        auto id = ctx.path_param("id");
        assert(id);
        assert(!ctx.path_param("missing"));
        assert(!ctx.query_param("missing"));
        auto name = ctx.query_param("name");
        assert(ctx.query().count("name") == 2);
        assert(ctx.header("X-Test") == "yes");
        assert(ctx.cookie("theme") == "dark");
        return text(200, std::string(*id) + ":" + std::string(name.value_or("")));
    });
    assert(added);
    assert(app.routes().size() == 1);
    assert(app.routes().front().operation_id == "getItem");
    cx::http::Request request;
    request.target = "/items/42?name=hello+world&name=second";
    assert(request.headers.append("X-Test", "yes"));
    assert(request.headers.append("Cookie","theme=dark"));
    auto response = app.dispatch(request);
    assert(response.status == 200);
    assert(body_text(response) == "42:hello world");
    assert(body_text(app.handler()(request)) == "42:hello world");
    request.target = "/missing";
    assert(app.dispatch(request).status == 404);
    request.target = "/items/42";
    request.method = "DELETE";
    assert(app.dispatch(request).status == 405);
    request.method = "GET";
    request.target = "/items/42?name=%ZZ";
    response = app.dispatch(request);
    assert(response.status == 400);
    assert(response.headers.first("Content-Type") == "application/problem+json");
    assert(body_text(response).find("invalid_query") != std::string::npos);
}

void test_registration() {
    App app;
    auto fn = [](const RequestContext&) { return text(201, "created"); };
    assert(app.add(item_route(), fn));
    auto duplicate = item_route();
    duplicate.operation_id = "other";
    auto result = app.add(duplicate, fn);
    assert(!result && result.error().code == AppErrorCode::route);
    assert(result.error().route_error);
    result = app.add(item_route(), fn);
    assert(!result && result.error().code == AppErrorCode::duplicate_operation);
    auto invalid = item_route();
    invalid.operation_id = "invalid";
    invalid.parameters.clear();
    result = app.add(invalid, fn);
    assert(!result && result.error().code == AppErrorCode::invalid_metadata);
    invalid.path = "/other";
    result = app.add(invalid, {});
    assert(!result && result.error().code == AppErrorCode::empty_handler);
    assert(app.routes().size() == 1);
    cx::http::Request request;
    request.target = "/other";
    assert(app.dispatch(request).status == 404);
    request.target = "/items/1";
    assert(app.dispatch(request).status == 201);
}

void test_handler_failure() {
    App app;
    RouteSpec spec;
    spec.path = "/failure";
    spec.operation_id = "failure";
    assert(app.add(spec, [](const RequestContext&) -> cx::http::Response {
        throw 1;
    }));
    cx::http::Request request;
    request.target = "/failure";
    auto response = app.dispatch(request);
    assert(response.status == 500);
    assert(response.headers.first("Content-Type") == "application/problem+json");
}
} // namespace

int main() {
    test_dispatch();
    test_registration();
    test_handler_failure();
}
