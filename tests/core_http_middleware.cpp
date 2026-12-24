// SPDX-License-Identifier: Apache-2.0
#include <cx/http/middleware.hpp>

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace cx::http;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

Request make_request() {
    Request request;
    request.target = "/original";
    return request;
}

Response make_response(unsigned status = 200) {
    Response response;
    response.status = status;
    return response;
}

void test_order_and_mutations() {
    Pipeline pipeline;
    std::vector<std::string> trace;

    require(pipeline.add([&](const Request& request, const Handler& next) {
        trace.emplace_back("outer-enter:" + request.target);
        Response response = next(request);
        trace.emplace_back("outer-exit");
        response.status = 201;
        return response;
    }).has_value(), "outer middleware should add");

    auto request_mw = request_hook([](Request& request) {
        request.target = "/changed";
    });
    require(request_mw.has_value(), "request hook should be created");
    require(pipeline.use(std::move(*request_mw)).has_value(), "request hook should add");

    auto response_mw = response_hook([&](Response& response) {
        trace.emplace_back("response-hook");
        response.reason = "Updated";
    });
    require(response_mw.has_value(), "response hook should be created");
    require(pipeline.add(std::move(*response_mw)).has_value(), "response hook should add");

    auto handler = pipeline.handler([&](const Request& request) {
        trace.emplace_back("handler:" + request.target);
        return make_response();
    });
    require(handler.has_value(), "handler should build");
    Response response = (*handler)(make_request());
    require((trace == std::vector<std::string>{"outer-enter:/original", "handler:/changed", "response-hook", "outer-exit"}), "middleware should enter in registration order and exit in reverse order");
    require(response.status == 201 && response.reason == "Updated", "response mutations should be visible");
}

void test_short_circuit_and_errors() {
    int calls = 0;
    Pipeline pipeline;
    require(pipeline.add([](const Request&, const Handler&) { return make_response(418); }).has_value(), "short-circuit middleware should add");
    auto handler = pipeline.handler([&](const Request&) { ++calls; return make_response(); });
    require(handler.has_value(), "short-circuit handler should build");
    require((*handler)(make_request()).status == 418 && calls == 0, "middleware should be able to skip the next handler");

    Pipeline throwing;
    require(throwing.add([](const Request&, const Handler& next) -> Response {
        Response response = next(make_request());
        throw std::runtime_error("middleware failure");
    }).has_value(), "throwing middleware should add");
    auto throwing_handler = throwing.handler([](const Request&) -> Response { throw std::runtime_error("handler failure"); });
    require(throwing_handler.has_value(), "throwing handler should build");
    bool propagated = false;
    try {
        static_cast<void>((*throwing_handler)(make_request()));
    } catch (const std::runtime_error& error) {
        propagated = std::string(error.what()) == "handler failure";
    }
    require(propagated, "handler exceptions should propagate through middleware");
}

void test_capacity_empty_and_snapshot() {
    Pipeline pipeline(PipelineOptions{1});
    require(pipeline.empty() && pipeline.size() == 0 && pipeline.capacity() == 1, "new pipeline should be empty with configured capacity");
    auto empty_handler = pipeline.handler([](const Request&) { return make_response(204); });
    require(empty_handler.has_value() && (*empty_handler)(make_request()).status == 204, "empty pipeline should call its final handler");

    require(pipeline.add([](const Request&, const Handler& next) { return next(make_request()); }).has_value(), "first middleware should fit");
    auto overflow = pipeline.add([](const Request&, const Handler& next) { return next(make_request()); });
    require(!overflow && overflow.error().code == MiddlewareErrorCode::capacity_exceeded, "middleware count should be bounded");
    auto snapshot = pipeline.handler([](const Request&) { return make_response(202); });
    require(snapshot.has_value(), "snapshot should build");
    pipeline.clear();
    require(pipeline.empty(), "clear should empty the builder");
    require((*snapshot)(make_request()).status == 202, "built handler should retain its middleware snapshot after clear");

    Pipeline copy = pipeline;
    require(copy.empty(), "pipeline should be copyable");
}

} // namespace

int main() {
    try {
        test_order_and_mutations();
        test_short_circuit_and_errors();
        test_capacity_empty_and_snapshot();
        std::cout << "core_http_middleware: all checks completed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "core_http_middleware: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
