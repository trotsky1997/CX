// SPDX-License-Identifier: Apache-2.0
#include <cx/api/stream_test_client.hpp>

#include <cassert>
#include <cstddef>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

std::vector<std::byte> to_bytes(std::string_view text) {
    std::vector<std::byte> result;
    result.reserve(text.size());
    for (unsigned char c : text) result.push_back(static_cast<std::byte>(c));
    return result;
}

std::string collect(const cx::api::StreamTestResponse& response) {
    std::string result;
    for (const auto& chunk : response.chunks)
        for (auto byte : chunk) result.push_back(static_cast<char>(byte));
    return result;
}

cx::http::Response make_stream(cx::http::ResponseCompletion completion) {
    cx::http::Response response;
    response.headers.set("Content-Type", "text/event-stream");
    auto stream = cx::http::ResponseStream::own(
        [index = 0]() mutable -> cx::http::ChunkResult {
            switch (index++) {
            case 0: return std::vector<std::byte>{};
            case 1: return to_bytes("data: one\n\n");
            case 2: return to_bytes("data: two\n\n");
            default: return std::nullopt;
            }
        });
    stream.trailers.set("X-Stream-End", "yes");
    response.stream = std::move(stream);
    response.completion = std::move(completion);
    return response;
}

void test_sse_dispatch() {
    int completions = 0;
    cx::api::App app;
    cx::api::RouteSpec route;
    route.path = "/events";
    route.operation_id = "events";
    auto added = app.add(std::move(route), [&](const cx::api::RequestContext&) {
        return make_stream(cx::http::ResponseCompletion::own([&] { ++completions; }));
    });
    assert(added);
    cx::api::StreamTestClientLimits limits;
    limits.chunk_bytes = 3;
    cx::api::StreamTestClient client(app, limits);
    auto result = client.send(cx::api::TestRequest("GET", "/events"));
    assert(result);
    assert(result->response.status == 200);
    assert(!result->response.stream);
    assert(result->response.body.empty());
    assert(result->response.headers.first("Content-Type") == "text/event-stream");
    assert(result->trailers.first("X-Stream-End") == "yes");
    assert(collect(*result) == "data: one\n\ndata: two\n\n");
    for (const auto& chunk : result->chunks) assert(!chunk.empty() && chunk.size() <= 3);
    assert(completions == 1);
    assert(!result->response.completion.complete());
    assert(completions == 1);
}

void test_failure_and_limits() {
    int completions = 0;
    auto completion = cx::http::ResponseCompletion::own([&] { ++completions; });
    cx::http::Response response;
    response.completion = completion;
    response.stream = cx::http::ResponseStream::own(
        [first = true]() mutable -> cx::http::ChunkResult {
            if (std::exchange(first, false)) return to_bytes("partial");
            throw std::runtime_error("producer failure");
        });
    auto failure = cx::api::StreamTestClient::consume(std::move(response));
    assert(!failure && failure.error().code == cx::api::TestClientErrorCode::producer_failed);
    assert(completion.status() == cx::http::CompletionStatus::cancelled);
    assert(completions == 0);

    cx::api::StreamTestClientLimits limits;
    limits.response.max_body_bytes = 2;
    auto byte_completion = cx::http::ResponseCompletion::own([&] { ++completions; });
    auto too_large = cx::api::StreamTestClient::consume(make_stream(byte_completion), {}, limits);
    assert(!too_large && too_large.error().code == cx::api::TestClientErrorCode::byte_limit);
    assert(byte_completion.status() == cx::http::CompletionStatus::cancelled);

    limits.response.max_body_bytes = 1024;
    limits.response.max_producer_calls = 1;
    auto call_completion = cx::http::ResponseCompletion::own([&] { ++completions; });
    auto too_many = cx::api::StreamTestClient::consume(make_stream(call_completion), {}, limits);
    assert(!too_many && too_many.error().code == cx::api::TestClientErrorCode::call_limit);
    assert(call_completion.status() == cx::http::CompletionStatus::cancelled);
    assert(completions == 0);
}

void test_cancellation() {
    std::stop_source source;
    int calls = 0;
    int completions = 0;
    auto completion = cx::http::ResponseCompletion::own([&] { ++completions; });
    cx::http::Response response;
    response.completion = completion;
    response.stream = cx::http::ResponseStream::own([&]() -> cx::http::ChunkResult {
        ++calls;
        source.request_stop();
        return std::nullopt;
    });
    auto result = cx::api::StreamTestClient::consume(std::move(response), source.get_token());
    assert(!result && result.error().code == cx::api::TestClientErrorCode::producer_failed);
    assert(calls == 1);
    assert(completions == 0);
    assert(completion.status() == cx::http::CompletionStatus::cancelled);
}

} // namespace

int main() {
    test_sse_dispatch();
    test_failure_and_limits();
    test_cancellation();
}
