// SPDX-License-Identifier: Apache-2.0
// Source-only cases; callable by any lightweight test harness.
#include "../support/cx/http/cache_policy.hpp"

#include <limits>

namespace cx::http::cache_policy_cases {

bool parses_known_and_quoted_extensions() {
    auto p = parse_cache_control("max-age=60, immutable, vendor=\"a,b\\\"c\"");
    return p && p.value->has(CacheDirectiveKind::immutable) &&
           p.value->delta(CacheDirectiveKind::max_age) == 60 &&
           p.value->directives.size() == 3 &&
           p.value->directives[2].value == std::string("a,b\"c");
}

bool rejects_malformed_and_overflow() {
    auto malformed = parse_cache_control("max-age=\"60\"");
    auto overflow = parse_cache_control("max-age=18446744073709551616");
    auto unterminated = parse_cache_control("x=\"oops");
    return !malformed && malformed.error == CacheDirectiveError::invalid_delta_seconds &&
           !overflow && overflow.error == CacheDirectiveError::invalid_delta_seconds &&
           !unterminated;
}

bool calculates_explicit_freshness() {
    auto p = parse_cache_control("max-age=120, must-revalidate");
    if (!p) return false;
    CacheFreshnessInput in;
    in.use = CacheUse::response;
    in.date = 1000;
    in.age = 10;
    in.now = 1050;
    auto fresh = calculate_cache_freshness(*p.value, in);
    in.now = 1200;
    auto stale = calculate_cache_freshness(*p.value, in);
    return fresh.fresh && fresh.current_age == 50 && fresh.freshness_remaining == 70 &&
           !stale.fresh && stale.requires_revalidation;
}

bool no_store_and_shared_max_age() {
    auto p = parse_cache_control("max-age=500, s-maxage=20, no-store");
    if (!p) return false;
    CacheFreshnessInput in;
    in.now = 1;
    in.use = CacheUse::response;
    auto shared = calculate_cache_freshness(*p.value, in);
    in.use = CacheUse::request;
    auto request = calculate_cache_freshness(*p.value, in);
    return !shared.cacheable && shared.lifetime == 20 && request.lifetime == 500;
}

bool saturated_age_stays_stale() {
    auto p = parse_cache_control("max-age=1");
    if (!p) return false;
    CacheFreshnessInput in;
    in.age = std::numeric_limits<std::uint64_t>::max();
    auto f = calculate_cache_freshness(*p.value, in);
    return !f.fresh && f.current_age == std::numeric_limits<std::uint64_t>::max();
}

} // namespace cx::http::cache_policy_cases
