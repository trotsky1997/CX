// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/test_client.hpp>
#include <cstddef>
#include <stop_token>
#include <vector>

namespace cx::api {

struct StreamTestClientLimits {
    TestClientLimits response{};
    // Maximum size of each collected chunk. Producer output may be larger.
    std::size_t chunk_bytes = 8192;
};

struct StreamTestResponse {
    // The stream is released after consumption. Its body is in chunks.
    cx::http::Response response;
    std::vector<std::vector<std::byte>> chunks;
    cx::http::Headers trailers;
};

class StreamTestClient {
public:
    explicit StreamTestClient(const App& app, StreamTestClientLimits limits = {}) noexcept;
    StreamTestClient(const App&&, StreamTestClientLimits = {}) = delete;

    TestClientResult<StreamTestResponse> send(const TestRequest& request) const;
    TestClientResult<StreamTestResponse> send(cx::http::Request request) const;

    // Consumes the response's producer once. Copies of a Response can share
    // producer state and must not be used for independent deliveries.
    static TestClientResult<StreamTestResponse> consume(
        cx::http::Response response, std::stop_token cancellation = {},
        StreamTestClientLimits limits = {});

private:
    const App& app_;
    StreamTestClientLimits limits_;
};

} // namespace cx::api
