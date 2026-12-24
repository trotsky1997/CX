// SPDX-License-Identifier: Apache-2.0
#include <cx/api/sse.hpp>
#include <cx/api/test_client.hpp>
#include <cx/api/openapi.hpp>

#include <cstddef>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace cx::api;
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
struct Counts { unsigned calls = 0, released = 0; };
struct Resource {
    Counts& counts;
    explicit Resource(Counts& value) : counts(value) {}
    ~Resource() { ++counts.released; }
};
std::string text_of(const std::vector<std::byte>& bytes) {
    std::string out;
    for (const auto byte : bytes) out.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return out;
}
RouteSpec route(std::string path, std::string operation) {
    RouteSpec spec; spec.path = std::move(path); spec.operation_id = std::move(operation);
    spec.responses.push_back(sse_response_spec());
    return spec;
}
std::vector<cx::http::Event> parse_events(const std::vector<std::byte>& bytes) {
    cx::http::EventParser parser;
    require(parser.feed(cx::Bytes(bytes.data(), bytes.size())));
    const auto finished = parser.finish(); require(finished && !finished->discarded_partial_event);
    return parser.take_events();
}

void actual_app_test_client_and_metadata() {
    App app; Counts counts;
    require(app.add(route("/events", "events"), [&](const RequestContext& context) {
        auto response = sse_response([owned = std::make_unique<Resource>(counts), &context, step = 0u]() mutable -> SseEventResult {
            ++owned->counts.calls;
            require(context.query_param("scope") == "kept alive");
            if (step++ == 0) return std::optional<cx::http::Event>{{"update", "42", "one\ntwo", 1500}};
            if (step == 2) return std::optional<cx::http::Event>{{"complete", "43", "done", {}}};
            return std::optional<cx::http::Event>{};
        });
        require(response); return std::move(*response);
    }));
    TestClient client(app);
    TestRequest request("GET", "/events"); request.query("scope", "kept alive");
    const auto response = client.send(request); require(response);
    require(response->response.status == 200 && !response->response.stream);
    require(response->response.headers.first("Content-Type") == "text/event-stream");
    require(response->response.headers.first("Cache-Control") == "no-cache, no-transform");
    require(!response->response.headers.first("Content-Length"));
    require(text_of(response->response.body) ==
        "event: update\nid: 42\nretry: 1500\ndata: one\ndata: two\n\n"
        "event: complete\nid: 43\ndata: done\n\n");
    const auto events = parse_events(response->response.body);
    require(events.size() == 2 && events[0] == (cx::http::Event{"update", "42", "one\ntwo", 1500}));
    require(events[1] == (cx::http::Event{"complete", "43", "done", {}}));
    require(counts.calls == 3 && counts.released == 1);
    const auto doc = openapi_document(app, {"SSE", "1.0", {}});
    require(doc.at("paths").at("/events").at("get").at("responses").at("200")
        .at("content").as<cx::json::object>().contains("text/event-stream"));
}

void event_count_is_a_clean_finite_boundary() {
    App app; Counts counts; SseOptions options; options.max_events = 2;
    require(app.add(route("/bounded", "bounded"), [&](const RequestContext&) {
        auto response = sse_response([owned = std::make_unique<Resource>(counts)]() -> SseEventResult {
            ++owned->counts.calls;
            return std::optional<cx::http::Event>{{"tick", "", "value", {}}};
        }, options);
        require(response); require(response->stream->max_producer_calls == 3);
        return std::move(*response);
    }));
    TestClient client(app);
    const auto response = client.send(TestRequest("GET", "/bounded")); require(response);
    require(parse_events(response->response.body).size() == 2);
    require(counts.calls == 2 && counts.released == 1); // No extra call to an infinite source.
}

void empty_eof_and_setup_failures_release_ownership() {
    for (unsigned mode = 0; mode != 6; ++mode) {
        Counts counts; SseOptions options;
        if (mode == 1) options.max_events = 0;
        if (mode == 2) options.max_bytes = 0;
        if (mode == 3) options.serializer.max_output_bytes = 0;
        if (mode == 4) options.max_events = std::numeric_limits<std::size_t>::max();
        if (mode == 5) options.headers.max_fields = 0;
        auto response = sse_response([owned = std::make_unique<Resource>(counts)]() -> SseEventResult {
            ++owned->counts.calls; return std::optional<cx::http::Event>{};
        }, options);
        if (mode == 0) {
            require(response && response->stream);
            const auto first = response->stream->producer();
            const auto second = response->stream->producer();
            require(first && !first->has_value() && second && !second->has_value());
            require(counts.calls == 1);
            response->stream.reset();
        } else {
            require(!response && counts.calls == 0);
            require(response.error().code == (mode == 5 ? SseErrorCode::header : SseErrorCode::invalid_options));
        }
        require(counts.released == 1);
    }
    SseProducer empty;
    const auto rejected = sse_response(std::move(empty));
    require(!rejected && rejected.error().code == SseErrorCode::invalid_producer);
}

void serialization_and_budget_failures_are_sticky() {
    for (unsigned mode = 0; mode != 3; ++mode) {
        Counts counts; SseOptions options;
        if (mode == 1) options.serializer.max_output_bytes = 4;
        if (mode == 2) options.max_bytes = 8;
        auto response = sse_response([owned = std::make_unique<Resource>(counts), mode]() -> SseEventResult {
            ++owned->counts.calls;
            return std::optional<cx::http::Event>{{mode == 0 ? "bad\nevent" : "", "", "x", {}}};
        }, options);
        require(response);
        const auto first = response->stream->producer();
        const auto again = response->stream->producer();
        require(!first && !again && counts.calls == 1);
        require(first.error().code == static_cast<int>(mode == 2 ? SseErrorCode::byte_limit : SseErrorCode::serialization));
        require(again.error().code == first.error().code && again.error().message == first.error().message);
        if (mode == 0) {
            require(first.error().message.find("cx.http.events.invalid_event_name") != std::string::npos);
            require(first.error().message.find("bad\nevent") == std::string::npos);
        }
        response->stream.reset(); require(counts.released == 1);
    }
}

void test_client_errors_release_owned_producers() {
    for (unsigned mode = 0; mode != 5; ++mode) {
        App app; Counts counts; SseOptions options; options.max_events = 3;
        if (mode == 2) options.max_bytes = 8;
        require(app.add(route("/failure", "failure"), [&](const RequestContext&) {
            auto response = sse_response([owned = std::make_unique<Resource>(counts), mode]() -> SseEventResult {
                ++owned->counts.calls;
                if (mode == 0) return std::unexpected(cx::http::ProducerError{"source unavailable", 77});
                if (mode == 1) throw std::runtime_error("private producer detail");
                return std::optional<cx::http::Event>{{"tick", "", "x", {}}};
            }, options);
            require(response); return std::move(*response);
        }));
        TestClientLimits limits;
        if (mode == 3) limits.max_body_bytes = 1;
        if (mode == 4) limits.max_producer_calls = 1;
        TestClient client(app, limits);
        const auto response = client.send(TestRequest("GET", "/failure"));
        require(!response && counts.released == 1);
        if (mode == 3) require(response.error().code == TestClientErrorCode::byte_limit);
        else if (mode == 4) require(response.error().code == TestClientErrorCode::call_limit);
        else require(response.error().code == TestClientErrorCode::producer_failed);
        if (mode == 0) require(response.error().detail == "source unavailable");
        if (mode == 1) require(response.error().detail.find("private producer detail") == std::string::npos);
    }
}
} // namespace

int main() {
    actual_app_test_client_and_metadata();
    event_count_is_a_clean_finite_boundary();
    empty_eof_and_setup_failures_release_ownership();
    serialization_and_budget_failures_are_sticky();
    test_client_errors_release_owned_producers();
}
