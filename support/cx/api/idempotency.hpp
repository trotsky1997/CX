// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/middleware.hpp>

#include <chrono>
#include <cstddef>
#include <vector>
#include <string>

namespace cx::api {

struct IdempotencyOptions {
    // Absolute path prefixes. A prefix matches itself and its descendants.
    std::vector<std::string> prefixes;
    std::size_t max_entries = 1024;
    std::size_t max_key_bytes = 256;
    std::size_t max_request_bytes = 1024 * 1024;
    std::size_t max_response_bytes = 1024 * 1024;
    std::chrono::steady_clock::duration ttl = std::chrono::minutes(10);
};

// Register with App::use. Only POST, PUT, PATCH and DELETE under the supplied
// prefixes are affected. A missing Idempotency-Key passes through. Invalid or
// repeated keys produce 400, conflicting requests and pending duplicates 409,
// and exhausted capacity or oversized requests 503.
//
// Keys are global to this middleware instance. Request equality includes the
// exact method, target, body and headers (header names are ASCII case
// insensitive, and ordering among distinct names is ignored). Applications
// should place authentication before this middleware and use separate instances
// for separate security domains. Copies share state.
//
// Completed entries expire after ttl. Pending entries remain reserved until the
// handler returns or throws. Streaming, upgraded and completion-bearing responses
// cannot be replayed and release their reservation after the handler returns.
// Invalid options throw std::invalid_argument during construction.
[[nodiscard]] cx::http::Middleware idempotency(IdempotencyOptions options);

} // namespace cx::api
