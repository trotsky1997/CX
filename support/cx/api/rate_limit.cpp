// SPDX-License-Identifier: Apache-2.0
#include <cx/api/rate_limit.hpp>
#include <cx/api/errors.hpp>

#include <chrono>
#include <cmath>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cx::api {
namespace {

using Bucket = cx::async::TokenBucket;
using Time = Bucket::time_point;

struct RateLimitState {
    explicit RateLimitState(RateLimitOptions value) : options(std::move(value)) {}

    RateLimitOptions options;
    std::mutex mutex;
    std::optional<Time> last_time;
    std::unordered_map<std::string, Bucket> buckets;
};

// Compute the positive tick distance without overflowing a signed duration,
// including when the two time points lie on opposite sides of the epoch.
std::optional<std::string> retry_seconds(Time now, Time next) {
    if (next <= now) return std::string("0");
    using Rep = Bucket::duration::rep;
    using Unsigned = std::make_unsigned_t<Rep>;
    const auto ticks = static_cast<Unsigned>(next.time_since_epoch().count()) -
                       static_cast<Unsigned>(now.time_since_epoch().count());
    using Seconds = std::chrono::duration<long double>;
    const auto seconds = std::ceil(Seconds(std::chrono::duration<Unsigned, Bucket::duration::period>{ticks}).count());
    // The upper bound is exclusive, avoiding conversion of a rounded 2^64.
    const auto limit = std::ldexp(1.0L, std::numeric_limits<std::uint64_t>::digits);
    if (!std::isfinite(seconds) || seconds >= limit) return std::nullopt;
    return std::to_string(static_cast<std::uint64_t>(seconds));
}

cx::http::Response rejected(std::optional<std::string> retry) {
    cx::http::Problem problem{};
    problem.status = 429;
    problem.title = "Too Many Requests";
    problem.detail = "The application rate limit has been exceeded.";
    std::vector<cx::http::Header> headers;
    if (retry) headers.push_back({"Retry-After", std::move(*retry)});
    return HttpError(std::move(problem), std::move(headers)).response();
}

} // namespace

cx::http::Middleware rate_limit(RateLimitOptions options) {
    if (options.capacity == 0 || options.refill_interval <= Bucket::duration::zero() ||
        options.max_keys == 0 || options.max_key_bytes == 0) {
        throw std::invalid_argument("rate_limit requires positive capacity, interval and key limits");
    }
    if (!options.clock) options.clock = [] { return Bucket::clock::now(); };
    auto state = std::make_shared<RateLimitState>(std::move(options));
    return [state = std::move(state)](const cx::http::Request& request,
                                      const cx::http::Handler& next) -> cx::http::Response {
        bool allowed = false;
        std::optional<std::string> retry;
        {
            std::lock_guard lock(state->mutex);
            auto key = state->options.key ? state->options.key(request) : std::string{};
            if (key.size() <= state->options.max_key_bytes) {
                auto it = state->buckets.find(key);
                if (it != state->buckets.end() || state->buckets.size() < state->options.max_keys) {
                    auto now = state->options.clock();
                    if (state->last_time && now < *state->last_time) now = *state->last_time;
                    state->last_time = now;
                    if (it == state->buckets.end()) {
                        it = state->buckets.try_emplace(std::move(key), state->options.capacity,
                                                        state->options.refill_interval, now).first;
                    }
                    allowed = it->second.try_acquire(now);
                    if (!allowed) {
                        if (const auto at = it->second.next_available(now)) retry = retry_seconds(now, *at);
                    }
                }
            }
        }
        if (!allowed) return rejected(std::move(retry));
        return next(request);
    };
}

} // namespace cx::api
