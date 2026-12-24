// SPDX-License-Identifier: Apache-2.0
#include <cx/api/stream_test_client.hpp>

#include <algorithm>
#include <exception>
#include <expected>
#include <utility>

namespace cx::api {
namespace {

std::unexpected<TestClientError> stream_error(TestClientErrorCode code, const char* detail) {
    return std::unexpected(TestClientError{code, detail});
}

} // namespace

StreamTestClient::StreamTestClient(const App& app, StreamTestClientLimits limits) noexcept
    : app_(app), limits_(limits) {}

TestClientResult<StreamTestResponse> StreamTestClient::send(const TestRequest& request) const {
    auto built = request.build();
    if (!built) return std::unexpected(std::move(built.error()));
    return send(std::move(*built));
}

TestClientResult<StreamTestResponse> StreamTestClient::send(cx::http::Request request) const {
    if (request.cancellation.stop_requested())
        return stream_error(TestClientErrorCode::producer_failed, "request cancelled");
    auto response = app_.dispatch(request);
    return consume(std::move(response), request.cancellation, limits_);
}

TestClientResult<StreamTestResponse> StreamTestClient::consume(
    cx::http::Response response, std::stop_token cancellation, StreamTestClientLimits limits) {
    cx::http::ResponseDelivery delivery(response.completion);
    if (!response.stream || !response.stream->producer || !response.body.empty() ||
        response.websocket || limits.chunk_bytes == 0)
        return stream_error(TestClientErrorCode::invalid_stream, "invalid streaming response or chunk size");

    auto& stream = *response.stream;
    const auto call_limit = std::min(limits.response.max_producer_calls, stream.max_producer_calls);
    std::vector<std::vector<std::byte>> chunks;
    std::size_t total = 0;
    std::size_t calls = 0;
    for (;;) {
        if (cancellation.stop_requested())
            return stream_error(TestClientErrorCode::producer_failed, "stream cancelled");
        if (calls >= call_limit)
            return stream_error(TestClientErrorCode::call_limit, "producer call limit exceeded");
        ++calls;
        auto next = [&]() -> cx::http::ChunkResult {
            try {
                return stream.producer();
            } catch (...) {
                throw;
            }
        };
        // Producer exceptions are reported like producer errors. Delivery's
        // destructor cancels pending completion on every unsuccessful exit.
        try {
            auto result = next();
            if (cancellation.stop_requested())
                return stream_error(TestClientErrorCode::producer_failed, "stream cancelled");
            if (!result)
                return stream_error(TestClientErrorCode::producer_failed, "stream producer failed");
            if (!*result) break;
            const auto& bytes = **result;
            if (bytes.size() > limits.response.max_body_bytes - total)
                return stream_error(TestClientErrorCode::byte_limit, "stream byte limit exceeded");
            total += bytes.size();
            for (std::size_t offset = 0; offset < bytes.size();) {
                const auto count = std::min(limits.chunk_bytes, bytes.size() - offset);
                chunks.emplace_back(bytes.begin() + offset, bytes.begin() + offset + count);
                offset += count;
            }
        } catch (const std::exception&) {
            return stream_error(TestClientErrorCode::producer_failed, "stream consumption failed");
        } catch (...) {
            return stream_error(TestClientErrorCode::producer_failed, "stream producer threw");
        }
    }

    auto trailers = std::move(stream.trailers);
    response.stream.reset();
    // All producer output and trailers have been collected successfully.
    delivery.complete();
    return StreamTestResponse{std::move(response), std::move(chunks), std::move(trailers)};
}

} // namespace cx::api
