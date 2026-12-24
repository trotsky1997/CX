// SPDX-License-Identifier: Apache-2.0
#include <cx/api/access_policy.hpp>

#include <cassert>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace {
using namespace cx::api;

struct AccessSettings {
    bool enabled = true;
};

std::string body_text(const cx::http::Response& response) {
    std::string result;
    for (auto byte : response.body) {
        result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    }
    return result;
}

cx::http::Response success() {
    cx::http::Response response;
    response.status = 200;
    response.reason = "OK";
    return response;
}

RouteSpec route(std::string path, std::string operation) {
    RouteSpec spec;
    spec.path = std::move(path);
    spec.operation_id = std::move(operation);
    return spec;
}

void expect_problem(const cx::http::Response& response, unsigned status,
                    std::string_view title) {
    assert(response.status == status);
    assert(response.headers.first("Content-Type") == "application/problem+json");
    auto body = body_text(response);
    assert(body.find("\"status\":" + std::to_string(status)) != std::string::npos);
    assert(body.find(title) != std::string::npos);
    assert(response.headers.first("Content-Length") == std::to_string(response.body.size()));
}

void test_route_local_policy() {
    App app;
    auto settings = std::make_shared<AccessSettings>();
    auto registered = app.dependencies().singleton(settings);
    assert(registered);
    int policy_calls = 0;
    int handler_calls = 0;
    const RequestContext* observed = nullptr;
    AccessPolicy policy = [&](const RequestContext& context) {
        ++policy_calls;
        observed = &context;
        auto dependency = context.dependency<AccessSettings>();
        if (!dependency || !(*dependency)->enabled) return AccessDecision::forbidden;
        auto mode = context.path_param("mode");
        assert(mode);
        assert(context.query_param("view") == "summary");
        assert(context.header("X-Test") == "present");
        assert(context.cookie("theme") == "dark");
        if (*mode == "identify") return AccessDecision::authentication_required;
        if (*mode == "deny") return AccessDecision::forbidden;
        return AccessDecision::allow;
    };
    Handler next = [&](const RequestContext& context) {
        assert(&context == observed);
        auto dependency = context.dependency<AccessSettings>();
        assert(dependency && *dependency == settings);
        ++handler_calls;
        return success();
    };
    auto spec = route("/protected/{mode}", "protectedRoute");
    spec.parameters.push_back({"mode", ParameterLocation::path, true, {}, "Test mode"});
    auto added = app.add(std::move(spec), authorize(std::move(next), std::move(policy), "Test realm=\"local\""));
    assert(added);
    added = app.add(route("/public", "publicRoute"), [](const RequestContext&) { return success(); });
    assert(added);

    cx::http::Request request;
    assert(request.headers.append("X-Test", "present"));
    assert(request.headers.append("Cookie", "theme=dark"));
    request.target = "/protected/allow?view=summary";
    auto response = app.dispatch(request);
    assert(response.status == 200 && policy_calls == 1 && handler_calls == 1);
    assert(!response.headers.first("WWW-Authenticate"));

    request.target = "/protected/identify?view=summary";
    response = app.dispatch(request);
    expect_problem(response, 401, "Unauthorized");
    assert(response.headers.first("WWW-Authenticate") == "Test realm=\"local\"");
    assert(policy_calls == 2 && handler_calls == 1);

    request.target = "/protected/deny?view=summary";
    response = app.dispatch(request);
    expect_problem(response, 403, "Forbidden");
    assert(!response.headers.first("WWW-Authenticate"));
    assert(policy_calls == 3 && handler_calls == 1);

    settings->enabled = false;
    request.target = "/protected/allow?view=summary";
    expect_problem(app.dispatch(request), 403, "Forbidden");
    request.target = "/public";
    assert(app.dispatch(request).status == 200);
    assert(policy_calls == 4 && handler_calls == 1);
    request.target = "/missing";
    assert(app.dispatch(request).status == 404);
}

void test_failure_and_challenge() {
    App app;
    int calls = 0;
    Handler next = [&](const RequestContext&) { ++calls; return success(); };
    auto add = [&](std::string path, Handler handler) {
        auto operation = path;
        auto result = app.add(route(std::move(path), std::move(operation)), std::move(handler));
        assert(result);
    };
    AccessPolicy identify = [](const RequestContext&) { return AccessDecision::authentication_required; };
    add("/no-challenge", authorize(next, identify));
    add("/bad-challenge", authorize(next, identify, "Test\r\nInjected: value"));
    add("/missing-policy", authorize(next, {}));
    add("/missing-handler", authorize({}, identify));
    add("/throw-policy", authorize(next, [](const RequestContext&) -> AccessDecision { throw 1; }));
    add("/invalid-decision", authorize(next, [](const RequestContext&) { return static_cast<AccessDecision>(99); }));
    add("/throw-handler", authorize([](const RequestContext&) -> cx::http::Response { throw 1; },
        [](const RequestContext&) { return AccessDecision::allow; }));

    cx::http::Request request;
    request.target = "/no-challenge";
    auto response = app.dispatch(request);
    expect_problem(response, 401, "Unauthorized");
    assert(!response.headers.first("WWW-Authenticate"));
    for (const char* path : {"/bad-challenge", "/missing-policy", "/missing-handler",
                             "/throw-policy", "/invalid-decision", "/throw-handler"}) {
        request.target = path;
        response = app.dispatch(request);
        expect_problem(response, 500, "Internal Server Error");
        assert(!response.headers.first("WWW-Authenticate"));
        assert(!response.headers.first("Injected"));
    }
    assert(calls == 0);
}

} // namespace

int main() {
    test_route_local_policy();
    test_failure_and_challenge();
}
