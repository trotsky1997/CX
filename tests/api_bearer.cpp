// SPDX-License-Identifier: Apache-2.0
#include <cx/api/app.hpp>
#include <cx/api/bearer.hpp>

#include <cassert>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

int main() {
    using namespace cx;
    using namespace cx::api;

    std::vector<std::string> observed;
    BearerOptions options;
    options.challenge = "Bearer realm=\"local-tests\"";
    options.required_scopes = {"read"};
    options.on_authenticated = [&observed](const http::Request&, const BearerPrincipal& principal) {
        observed.push_back(principal.subject);
    };
    auto middleware = bearer_middleware(
        [](std::string_view token) -> std::optional<BearerPrincipal> {
            if (token == "sample-read") return BearerPrincipal{"reader", {"read"}};
            if (token == "sample-no-scope") return BearerPrincipal{"limited", {"profile"}};
            return std::nullopt;
        }, std::move(options));
    assert(middleware);

    App app;
    auto installed = app.use(std::move(*middleware));
    assert(installed);
    RouteSpec route;
    route.method = "GET";
    route.path = "/private";
    route.operation_id = "private_resource";
    assert(app.add(std::move(route), [](const RequestContext&) {
        http::Response response;
        response.status = 200;
        response.body = {std::byte{'o'},std::byte{'k'}};
        return response;
    }));

    auto request = [](std::string authorization = {}) {
        http::Request request;
        request.method = "GET";
        request.target = "/private";
        if (!authorization.empty()) request.headers.set("Authorization", authorization);
        return request;
    };

    const auto missing = app.dispatch(request());
    assert(missing.status == 401);
    assert(missing.headers.first("WWW-Authenticate") == "Bearer realm=\"local-tests\"");

    const auto accepted = app.dispatch(request("Bearer sample-read"));
    assert(accepted.status == 200);
    assert(observed.size() == 1 && observed.front() == "reader");

    const auto invalid = app.dispatch(request("Bearer invalid-sample"));
    assert(invalid.status == 401);
    assert(invalid.headers.first("WWW-Authenticate")->find("invalid_token") != std::string_view::npos);

    const auto insufficient = app.dispatch(request("Bearer sample-no-scope"));
    assert(insufficient.status == 403);
    assert(insufficient.headers.first("WWW-Authenticate")->find("insufficient_scope") != std::string_view::npos);

    const auto malformed = app.dispatch(request("Basic sample-read"));
    assert(malformed.status == 401);

    auto invalid_config = bearer_middleware({}, {});
    assert(!invalid_config);
    return 0;
}
