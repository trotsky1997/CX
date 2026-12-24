// SPDX-License-Identifier: Apache-2.0
#include <cx/http/events.hpp>
#include <cx/http/middleware.hpp>
#include <cx/http/problem.hpp>
#include <cx/http/range.hpp>
#include <cx/http/router.hpp>

#include <cassert>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace cx::http;

Response response(unsigned status, std::string_view body = {}) {
    Response result;
    result.status = status;
    result.body.reserve(body.size());
    for (const unsigned char ch : body) {
        result.body.push_back(static_cast<std::byte>(ch));
    }
    return result;
}

std::string body_text(const Response& res) {
    std::string result;
    result.reserve(res.body.size());
    for (const std::byte ch : res.body) {
        result.push_back(static_cast<char>(std::to_integer<unsigned char>(ch)));
    }
    return result;
}

void test_router_methods_paths_and_rejection() {
    Router router;
    assert(router.get("/items/{id}", [](const Request&, RouteParams params) {
        return response(200, params.at("id"));
    }));
    assert(router.post("/items", [](const Request&, RouteParams) {
        return response(201, "created");
    }));

    Request request;
    request.method = "GET";
    request.target = "/items/alpha";
    auto matched = router.dispatch(request);
    assert(matched.status == 200);
    assert(body_text(matched) == "alpha");

    request.method = "POST";
    request.target = "/items";
    assert(router.dispatch(request).status == 201);

    request.method = "GET";
    request.target = "/missing";
    assert(router.dispatch(request).status == 404);

    request.target = "/items/alpha";
    request.method = "DELETE";
    assert(router.dispatch(request).status == 405);

    const auto bad_path = router.add("GET", "/items/../secret", [](const Request&, RouteParams) {
        return response(200);
    });
    assert(!bad_path);
    assert(bad_path.error().code == RouteErrorCode::invalid_path);
}

void test_middleware_pipeline_and_release() {
    Pipeline pipeline(PipelineOptions{.max_middlewares = 2});
    auto request_mw = request_hook([](Request& req) { req.headers.set("X-Trace", "yes"); });
    auto response_mw = response_hook([](Response& res) { res.status = 202; });
    assert(request_mw && response_mw);
    assert(pipeline.add(std::move(*request_mw)));
    assert(pipeline.add(std::move(*response_mw)));
    auto overflow = pipeline.add([](const Request&, const Handler& next) { return next(Request{}); });
    assert(!overflow);
    assert(overflow.error().code == MiddlewareErrorCode::capacity_exceeded);

    auto built = pipeline.handler([](const Request& req) {
        assert(req.headers.get("X-Trace") == std::optional<std::string_view>{"yes"});
        return response(200, "ok");
    });
    assert(built);
    pipeline.clear();
    Request req;
    auto result = (*built)(req);
    assert(result.status == 202);
    assert(body_text(result) == "ok");

    assert(!response_header("Bad Name", "x"));
    assert(!request_hook({}));
}

void test_unsatisfiable_ranges() {
    auto resolved = parse_and_resolve_range("bytes=20-30", 10);
    assert(resolved);
    assert(resolved->status == RangeSatisfaction::unsatisfiable);
    assert(resolved->ranges.empty());
    assert(resolved->unsatisfiable_count == 1);

    auto empty_representation = parse_and_resolve_range("bytes=0-", 0);
    assert(empty_representation);
    assert(!empty_representation->is_satisfiable());

    auto malformed = parse_range("bytes=4-2");
    assert(!malformed);
    assert(malformed.error() == RangeParseError::invalid_range);
}

void test_event_escaping_and_partial_input() {
    Event event{.event = "update", .id = "42", .data = "first\nsecond", .retry = 250};
    auto serialized = serialize_event(event);
    assert(serialized);
    assert(serialized->find("event: update\n") != std::string::npos);
    assert(serialized->find("id: 42\n") != std::string::npos);
    assert(serialized->find("data: first\ndata: second\n") != std::string::npos);
    assert(serialized->find("retry: 250\n") != std::string::npos);

    EventParser parser;
    const std::string first = "id: 9\ndata: hel";
    auto feed_one = parser.feed(cx::Bytes{reinterpret_cast<const std::byte*>(first.data()), first.size()});
    assert(feed_one);
    assert(parser.has_pending_partial());
    const std::string second = "lo\n\n";
    auto feed_two = parser.feed(cx::Bytes{reinterpret_cast<const std::byte*>(second.data()), second.size()});
    assert(feed_two);
    assert(feed_two->events_dispatched == 1);
    auto parsed = parser.pop_event();
    assert(parsed);
    assert(parsed->id == "9");
    assert(parsed->data == "hello");

    assert(parser.finish());
    auto after_finish = parser.feed(cx::Bytes{});
    assert(!after_finish);
    assert(after_finish.error().kind() == EventErrorCode::already_finished);
}

void test_bounded_problem_response() {
    Problem problem;
    problem.status = 422;
    problem.title = "Invalid input";
    problem.detail = "A field is invalid";
    problem.errors.push_back({"name", "required", "Name is required"});

    ProblemResponseOptions options;
    options.serialize.max_bytes = 4096;
    auto built = build_problem_response(problem, options);
    assert(built);
    assert(built->status == 422);
    assert(built->headers.get("Content-Type") == std::optional<std::string_view>{"application/problem+json"});

    ProblemSerializeOptions tiny;
    tiny.max_bytes = 8;
    auto too_large = serialize_problem_json(problem, tiny);
    assert(!too_large);
    assert(too_large.error().code == ProblemErrorCode::output_too_large);

    Problem invalid = problem;
    invalid.status = 200;
    ProblemSerializeOptions require_error;
    require_error.require_error_status = true;
    auto invalid_status = serialize_problem_json(invalid, require_error);
    assert(!invalid_status);
    assert(invalid_status.error().code == ProblemErrorCode::invalid_status);
}
} // namespace

int main() {
    test_router_methods_paths_and_rejection();
    test_middleware_pipeline_and_release();
    test_unsatisfiable_ranges();
    test_event_escaping_and_partial_input();
    test_bounded_problem_response();
}
