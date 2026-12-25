// SPDX-License-Identifier: Apache-2.0
#include <cx/api/request_id.hpp>

#include <atomic>
#include <limits>
#include <memory>
#include <mutex>
#include <utility>

namespace cx::api {
namespace {

bool valid_header_name(std::string_view name) noexcept {
    if (name.empty()) return false;
    for (const unsigned char c : name) {
        const bool alpha = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        const bool digit = c >= '0' && c <= '9';
        if (!alpha && !digit && c != '!' && c != '#' && c != '$' && c != '%' &&
            c != '&' && c != '\'' && c != '*' && c != '+' && c != '-' &&
            c != '.' && c != '^' && c != '_' && c != '`' && c != '|' && c != '~') {
            return false;
        }
    }
    return true;
}

cx::http::Response bad_request() {
    cx::http::Response response;
    response.status = 400;
    response.reason = "Bad Request";
    return response;
}

cx::http::Response generator_error() {
    cx::http::Response response;
    response.status = 500;
    response.reason = "Internal Server Error";
    return response;
}

} // namespace

std::expected<void, RequestIdError> validate_request_id(
    std::string_view value, std::size_t max_id_bytes) {
    if (max_id_bytes == 0 || value.empty() || value.size() > max_id_bytes) {
        return std::unexpected(RequestIdError{
            RequestIdErrorCode::invalid_id,
            "request ID must be non-empty and within the configured byte limit"});
    }
    for (const unsigned char c : value) {
        const bool alpha = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        const bool digit = c >= '0' && c <= '9';
        if (!alpha && !digit && c != '-' && c != '_' && c != '.') {
            return std::unexpected(RequestIdError{
                RequestIdErrorCode::invalid_id,
                "request ID contains a character outside the safe ASCII alphabet"});
        }
    }
    return {};
}

std::expected<cx::http::Middleware, RequestIdError> request_id(RequestIdOptions options) {
    if (!valid_header_name(options.header_name)) {
        return std::unexpected(RequestIdError{
            RequestIdErrorCode::invalid_header_name, "invalid request ID header name"});
    }
    if (options.max_id_bytes == 0) {
        return std::unexpected(RequestIdError{
            RequestIdErrorCode::invalid_limits, "max_id_bytes must be greater than zero"});
    }

    auto counter = std::make_shared<std::atomic<unsigned long long>>(0);
    auto generator_mutex = std::make_shared<std::mutex>();
    auto name = std::move(options.header_name);
    const auto limit = options.max_id_bytes;
    const bool accept = options.accept_incoming;
    auto generator = std::move(options.generator);

    return cx::http::Middleware{
        [counter = std::move(counter), generator_mutex = std::move(generator_mutex), name = std::move(name), limit, accept,
         generator = std::move(generator)](const cx::http::Request& original,
                                           const cx::http::Handler& next) mutable {
            std::string id;
            if (accept) {
                const auto values = original.headers.all(name);
                if (values.size() > 1) return bad_request();
                if (values.size() == 1) {
                    if (!validate_request_id(values.front(), limit)) return bad_request();
                    id.assign(values.front());
                }
            }

            if (id.empty()) {
                if (generator) {
                    try {
                        std::lock_guard lock(*generator_mutex);
                        id = generator();
                    } catch (...) {
                        return generator_error();
                    }
                } else {
                    const auto value = counter->fetch_add(1, std::memory_order_relaxed);
                    id = std::to_string(value);
                }
                if (!validate_request_id(id, limit)) return generator_error();
            }

            cx::http::Request request = original;
            if (!request.headers.set(name, id)) return bad_request();
            cx::http::Response response = next(request);
            if (!response.headers.set(name, id)) return bad_request();
            return response;
        }};
}

} // namespace cx::api
