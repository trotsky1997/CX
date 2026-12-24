// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/json.hpp>
#include <expected>
#include <cstddef>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace cx::api {

enum class TestClientErrorCode {
    invalid_header,
    invalid_request,
    json_encode,
    json_decode,
    invalid_stream,
    producer_failed,
    byte_limit,
    call_limit
};

struct TestClientError {
    TestClientErrorCode code;
    std::string detail;
};

template<class T>
using TestClientResult = std::expected<T, TestClientError>;

struct TestClientLimits {
    std::size_t max_body_bytes = 16u * 1024u * 1024u;
    std::size_t max_producer_calls = 65'537;
};

class TestRequest {
public:
    TestRequest(std::string method, std::string path);
    TestRequest& query(std::string name, std::string value);
    TestRequest& header(std::string name, std::string value);
    TestRequest& set_header(std::string name, std::string value);
    TestRequest& cancel_with(std::stop_token token) noexcept { cancellation_=token; return *this; }
    TestRequest& bytes(std::vector<std::byte> body);
    TestRequest& bytes(std::string_view body);
    TestClientResult<void> json(const cx::json::value& value);
    TestClientResult<cx::http::Request> build() const;

private:
    struct HeaderSetting {
        std::string name;
        std::string value;
        bool replace;
    };
    std::string method_;
    std::string path_;
    std::vector<cx::http::Header> query_;
    std::vector<HeaderSetting> headers_;
    std::vector<std::byte> body_;
    std::stop_token cancellation_;
};

struct TestResponse {
    // The body is collected, and the producer has been released.
    cx::http::Response response;
    std::optional<cx::http::Headers> trailers;
};

class TestClient {
public:
    explicit TestClient(const App& app, TestClientLimits limits = {}) noexcept;
    TestClient(const App&&, TestClientLimits = {}) = delete;

    TestClientResult<TestResponse> send(const TestRequest& request) const;
    TestClientResult<TestResponse> send(cx::http::Request request) const;
    static TestClientResult<cx::json::value> json(const TestResponse& response);

private:
    const App& app_;
    TestClientLimits limits_;
};

} // namespace cx::api
