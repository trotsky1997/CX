// SPDX-License-Identifier: Apache-2.0
#include <cx/api/test_client.hpp>

#include <exception>
#include <type_traits>
#include <utility>

namespace cx::api {
namespace {

std::unexpected<TestClientError> failure(TestClientErrorCode code, std::string detail) {
    return std::unexpected(TestClientError{code, std::move(detail)});
}

std::vector<std::byte> as_bytes(std::string_view text) {
    std::vector<std::byte> result;
    result.reserve(text.size());
    for (unsigned char c : text) result.push_back(static_cast<std::byte>(c));
    return result;
}

std::string as_text(const std::vector<std::byte>& bytes) {
    std::string result;
    result.reserve(bytes.size());
    for (auto c : bytes) result.push_back(static_cast<char>(std::to_integer<unsigned char>(c)));
    return result;
}

void encode_component(std::string& out, std::string_view input) {
    constexpr char hex[] = "0123456789ABCDEF";
    for (unsigned char c : input) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
}

// Accept a string or an error-bearing serialization result.
template<class R>
TestClientResult<std::string> serialized_text(R&& result) {
    if constexpr (std::is_convertible_v<R, std::string>) {
        return std::string(std::forward<R>(result));
    } else {
        if (!result) return failure(TestClientErrorCode::json_encode, "JSON serialization failed");
        return std::string(std::move(*result));
    }
}

} // namespace

TestRequest::TestRequest(std::string method, std::string path)
    : method_(std::move(method)), path_(std::move(path)) {}

TestRequest& TestRequest::query(std::string name, std::string value) {
    query_.push_back({std::move(name), std::move(value)});
    return *this;
}

TestRequest& TestRequest::header(std::string name, std::string value) {
    headers_.push_back({std::move(name), std::move(value), false});
    return *this;
}

TestRequest& TestRequest::set_header(std::string name, std::string value) {
    headers_.push_back({std::move(name), std::move(value), true});
    return *this;
}

TestRequest& TestRequest::bytes(std::vector<std::byte> body) {
    body_ = std::move(body);
    return *this;
}

TestRequest& TestRequest::bytes(std::string_view body) {
    body_ = as_bytes(body);
    return *this;
}

TestClientResult<void> TestRequest::json(const cx::json::value& value) {
    try {
        auto text = serialized_text(cx::json::stringify(value));
        if (!text) return std::unexpected(text.error());
        auto body = as_bytes(*text);
        headers_.push_back({"Content-Type", "application/json", true});
        body_ = std::move(body);
        return {};
    } catch (const std::exception& e) {
        return failure(TestClientErrorCode::json_encode, e.what());
    } catch (...) {
        return failure(TestClientErrorCode::json_encode, "JSON serialization threw an exception");
    }
}

TestClientResult<cx::http::Request> TestRequest::build() const {
    if (method_.empty() || path_.empty() || path_.front() != '/' ||
        path_.find_first_of("?#\r\n \t") != std::string::npos) {
        return failure(TestClientErrorCode::invalid_request, "Expected a method and an absolute path without a query or fragment");
    }
    for (unsigned char c : method_) {
        if (c < 'A' || c > 'Z')
            return failure(TestClientErrorCode::invalid_request, "Method must contain uppercase letters");
    }
    cx::http::Request request;
    request.method = method_;
    request.target = path_;
    request.cancellation=cancellation_;
    bool first = true;
    for (const auto& field : query_) {
        request.target += first ? '?' : '&';
        first = false;
        encode_component(request.target, field.name);
        request.target += '=';
        encode_component(request.target, field.value);
    }
    for (const auto& field : headers_) {
        auto added = field.replace ? request.headers.set(field.name, field.value)
                                   : request.headers.append(field.name, field.value);
        if (!added) return failure(TestClientErrorCode::invalid_header, "Invalid or excessive header: " + field.name);
    }
    request.body = body_;
    return request;
}

TestClient::TestClient(const App& app, TestClientLimits limits) noexcept
    : app_(app), limits_(limits) {}

TestClientResult<TestResponse> TestClient::send(const TestRequest& request) const {
    auto built = request.build();
    if (!built) return std::unexpected(built.error());
    return send(std::move(*built));
}

TestClientResult<TestResponse> TestClient::send(cx::http::Request request) const {
    auto response = app_.dispatch(request);
    cx::http::ResponseDelivery delivery(response.completion);
    if (response.body.size() > limits_.max_body_bytes)
        return failure(TestClientErrorCode::byte_limit, "Response body exceeds byte limit");
    TestResponse result;
    if (response.stream) {
        // Keep the callback in this scope so every exit releases its captured context.
        auto stream = std::move(*response.stream);
        response.stream.reset();
        if (!response.body.empty() || !stream.producer)
            return failure(TestClientErrorCode::invalid_stream, "Stream requires a producer and an empty buffered body");
        const auto call_limit = limits_.max_producer_calls < stream.max_producer_calls
            ? limits_.max_producer_calls : stream.max_producer_calls;
        try {
            bool finished = false;
            for (std::size_t calls = 0; calls < call_limit; ++calls) {
                auto next = stream.producer();
                if (!next) return failure(TestClientErrorCode::producer_failed, next.error().message);
                if (!*next) {
                    finished = true;
                    break;
                }
                auto& chunk = **next;
                if (chunk.size() > limits_.max_body_bytes - response.body.size())
                    return failure(TestClientErrorCode::byte_limit, "Stream exceeds response byte limit");
                response.body.insert(response.body.end(), chunk.begin(), chunk.end());
            }
            if (!finished) return failure(TestClientErrorCode::call_limit, "Stream exceeds producer call limit");
        } catch (const std::exception& e) {
            return failure(TestClientErrorCode::producer_failed, e.what());
        } catch (...) {
            return failure(TestClientErrorCode::producer_failed, "Stream producer threw an exception");
        }
        result.trailers = std::move(stream.trailers);
    }
    result.response = std::move(response);
    static_cast<void>(delivery.complete());
    return result;
}

TestClientResult<cx::json::value> TestClient::json(const TestResponse& response) {
    try {
        auto text = as_text(response.response.body);
        auto parsed = cx::json::parse(text);
        if (!parsed) return failure(TestClientErrorCode::json_decode, "Response body is not valid JSON");
        return std::move(*parsed);
    } catch (const std::exception& e) {
        return failure(TestClientErrorCode::json_decode, e.what());
    } catch (...) {
        return failure(TestClientErrorCode::json_decode, "JSON parsing threw an exception");
    }
}

} // namespace cx::api
