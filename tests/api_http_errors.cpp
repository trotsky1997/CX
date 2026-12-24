// SPDX-License-Identifier: Apache-2.0
#include <cx/api/app.hpp>
#include <cx/api/async_handler.hpp>
#include <cx/api/errors.hpp>
#include <cx/api/typed.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <exception>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using cx::api::App;
using cx::api::HttpError;
using cx::api::RequestContext;
using cx::api::RouteSpec;
using cx::http::Problem;
using cx::http::Response;
using cx::async::EventLoop;
using cx::async::Task;
using namespace std::chrono_literals;

Problem declared_problem() {
    Problem problem;
    problem.type = "https://example.test/problems/conflict";
    problem.title = "Conflict";
    problem.status = 409;
    problem.detail = "The item already exists";
    problem.instance = "/items/42";
    problem.errors.push_back({"name", "duplicate", "Name is already used"});
    return problem;
}

HttpError declared_error() {
    return HttpError(declared_problem(), {{"X-Error-Code", "duplicate"}});
}

std::string body_text(const Response& response) {
    std::string text;
    for (auto byte : response.body) text.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return text;
}

void check_declared(const Response& response) {
    assert(response.status == 409);
    assert(response.headers.first("Content-Type") == "application/problem+json");
    assert(response.headers.first("X-Error-Code") == "duplicate");
    assert(response.headers.first("Content-Length") == std::to_string(response.body.size()));
    const auto body = body_text(response);
    assert(body.find("https://example.test/problems/conflict") != std::string::npos);
    assert(body.find("The item already exists") != std::string::npos);
    assert(body.find("/items/42") != std::string::npos);
    assert(body.find("duplicate") != std::string::npos);
    assert(body.find("Name is already used") != std::string::npos);
}

void check_private(const Response& response) {
    assert(response.status == 500);
    assert(response.headers.first("Content-Type") == "application/problem+json");
    const auto body = body_text(response);
    assert(body.find("Internal Server Error") != std::string::npos);
    assert(body.find("private secret") == std::string::npos);
}

RouteSpec route(std::string path, std::string operation) {
    RouteSpec spec;
    spec.path = std::move(path);
    spec.operation_id = std::move(operation);
    return spec;
}

Response dispatch(const App& app, std::string target) {
    cx::http::Request request;
    request.target = std::move(target);
    return app.dispatch(request);
}

struct Input {
    std::string name;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Input::name>("name"));
    }
};

struct Output {
    std::string value;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Output::value>("value"));
    }
};

struct JsonContext {
    cx::http::Request value;
    const cx::http::Request& request() const { return value; }
};

JsonContext json_context() {
    JsonContext context;
    (void)context.value.headers.set("Content-Type", "application/json");
    constexpr std::string_view body = R"({"name":"item"})";
    for (char ch : body) context.value.body.push_back(static_cast<std::byte>(ch));
    return context;
}

void test_ownership_and_conversion() {
    auto error = [] {
        auto problem = declared_problem();
        std::vector<cx::http::Header> headers{{"X-Error-Code", "duplicate"}};
        HttpError result(problem, headers);
        problem.title.clear();
        problem.errors.clear();
        headers.front().value.clear();
        return result;
    }();
    assert(std::string_view(error.what()) == "HTTP error");
    assert(error.problem().title == "Conflict");
    assert(error.problem().errors.size() == 1);
    check_declared(error.response());
    check_declared(cx::api::http_error_response(error));
    try {
        throw error;
    } catch (const std::exception& caught) {
        assert(std::string_view(caught.what()) == "HTTP error");
    }
}

void test_invalid_errors() {
    for (unsigned status : {200u, 399u, 600u}) {
        auto problem = declared_problem();
        problem.status = status;
        check_private(HttpError(std::move(problem)).response());
    }
    auto problem = declared_problem();
    problem.detail = std::string(1, static_cast<char>(0xff));
    check_private(HttpError(std::move(problem)).response());
    check_private(HttpError(declared_problem(), {{"X-Test", "bad\r\nInjected: value"}}).response());
    check_private(HttpError(declared_problem(), {{"Bad Name", "value"}}).response());
}

void test_direct_routes() {
    App app;
    const auto declared = app.add(route("/declared", "declared"), [](const RequestContext&) -> Response {
        throw declared_error();
    });
    assert(declared);
    const auto generic = app.add(route("/generic", "generic"), [](const RequestContext&) -> Response {
        throw std::runtime_error("private secret");
    });
    assert(generic);
    const auto unknown = app.add(route("/unknown", "unknown"), [](const RequestContext&) -> Response {
        throw 42;
    });
    assert(unknown);
    check_declared(dispatch(app, "/declared"));
    check_private(dispatch(app, "/generic"));
    check_private(dispatch(app, "/unknown"));
}

void test_typed() {
    auto context = json_context();
    auto declared = [](Input) -> Output { throw declared_error(); };
    check_declared(cx::api::invoke_typed<Input, Output>(context, declared));
    auto generic = [](Input) -> Output { throw std::runtime_error("private secret"); };
    check_private(cx::api::invoke_typed<Input, Output>(context, generic));

    App app;
    const auto added = cx::api::add_typed<Input, Output>(app, route("/typed", "typed"), declared);
    assert(added);
    context.value.target = "/typed";
    context.value.method = "GET";
    check_declared(app.dispatch(context.value));
}

void test_middleware() {
    App app;
    const auto added = app.add(route("/ok", "ok"), [](const RequestContext&) {
        Response response;
        response.status = 200;
        return response;
    });
    assert(added);
    const auto middleware = app.use([](const cx::http::Request& request, const cx::http::Handler& next) -> Response {
        if (request.target == "/declared") throw declared_error();
        if (request.target == "/generic") throw std::runtime_error("private secret");
        return next(request);
    });
    assert(middleware);
    check_declared(dispatch(app, "/declared"));
    check_private(dispatch(app, "/generic"));
    assert(dispatch(app, "/ok").status == 200);
}

Task<Response> async_declared(const RequestContext&, EventLoop& loop, std::stop_token token) {
    auto slept = co_await loop.sleep_for(1ms, token);
    if (!slept) throw std::runtime_error("private secret");
    throw declared_error();
    co_return Response{};
}

Task<Response> async_generic(const RequestContext&, EventLoop& loop, std::stop_token token) {
    auto slept = co_await loop.sleep_for(1ms, token);
    if (!slept) throw std::runtime_error("private secret");
    throw std::runtime_error("private secret");
    co_return Response{};
}

Task<Response> async_invalid(const RequestContext&, EventLoop&, std::stop_token) {
    auto problem = declared_problem();
    problem.status = 200;
    throw HttpError(std::move(problem));
    co_return Response{};
}

void test_async() {
    App app;
    const auto declared = cx::api::add_async(app, route("/declared", "asyncDeclared"), async_declared);
    const auto generic = cx::api::add_async(app, route("/generic", "asyncGeneric"), async_generic);
    const auto invalid = cx::api::add_async(app, route("/invalid", "asyncInvalid"), async_invalid);
    assert(declared && generic && invalid);
    check_declared(dispatch(app, "/declared"));
    check_private(dispatch(app, "/generic"));
    check_private(dispatch(app, "/invalid"));
}

} // namespace

int main() {
    test_ownership_and_conversion();
    test_invalid_errors();
    test_direct_routes();
    test_typed();
    test_middleware();
    test_async();
}
