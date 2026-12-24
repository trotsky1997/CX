// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/async/token_bucket.hpp>
#include <cx/http/middleware.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace cx::api {

// The callback must derive a bounded, application-defined key from the request.
// An empty callback selects a single global bucket. Empty keys are valid.
using RateLimitKey = std::function<std::string(const cx::http::Request&)>;
using RateLimitClock = std::function<cx::async::TokenBucket::time_point()>;

struct RateLimitOptions {
    std::uint64_t capacity = 1;
    cx::async::TokenBucket::duration refill_interval = std::chrono::seconds(1);
    std::size_t max_keys = 1024;
    std::size_t max_key_bytes = 256;
    RateLimitKey key;
    RateLimitClock clock;
};

// Creates an opt-in middleware. Each invocation creates independent state;
// copies of the returned middleware share that state. Register it with App::use.
//
// At most max_keys buckets are retained. Existing keys continue to work when
// the table is full, and new keys are rejected with 429. Buckets are never
// evicted, so a key cannot reset its allowance through table churn. Oversized
// keys are also rejected. No retry time is advertised for either case.
//
// A bucket starts full and earns one token per refill_interval. A depleted
// bucket returns 429 with Retry-After in whole seconds when representable.
// The clock defaults to steady_clock::now. Injected clock readings are clamped
// to the latest observed time if the clock moves backwards.
//
// Key and clock callbacks execute under the state mutex. They must not reenter
// this middleware. Exceptions from callbacks propagate to the caller.
// Invalid options throw std::invalid_argument during construction.
[[nodiscard]] cx::http::Middleware rate_limit(RateLimitOptions options = {});

} // namespace cx::api
