// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/middleware.hpp>
#include <expected>
#include <functional>
#include <string>
#include <string_view>

namespace cx::api {

enum class RequestIdErrorCode {
    invalid_header_name,
    invalid_limits,
    empty_generator,
    invalid_id,
    duplicate_incoming_header,
    invalid_incoming_id,
    header_update_failed
};

struct RequestIdError {
    RequestIdErrorCode code;
    std::string detail;
};

struct RequestIdOptions {
    std::string header_name = "X-Request-Id";
    std::size_t max_id_bytes = 128;
    // When true, a single valid incoming value is reused. Duplicate or malformed
    // incoming values fail closed with a structured request-local error.
    bool accept_incoming = false;
    // If empty, a thread-safe per-middleware counter supplies decimal IDs.
    std::function<std::string()> generator;
};

// Request IDs use a deliberately narrow safe alphabet: ASCII letters, digits,
// hyphen, underscore, and period. Empty values and values over the configured
// bound are rejected.
[[nodiscard]] std::expected<void, RequestIdError> validate_request_id(
    std::string_view value, std::size_t max_id_bytes = 128);

// Returns an owned middleware suitable for app.use(...). The selected ID is
// copied into the request passed to downstream handlers and set on the response.
// Each middleware owns its counter and generator; there is no global state.
[[nodiscard]] std::expected<cx::http::Middleware, RequestIdError> request_id(
    RequestIdOptions options = {});

} // namespace cx::api
