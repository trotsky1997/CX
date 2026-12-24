// SPDX-License-Identifier: Apache-2.0
#include <cx/http/cache_freshness.hpp>

#include <cassert>
#include <cstdint>
#include <limits>
#include <string_view>

namespace {
using namespace cx::http;

void add(Headers& headers, std::string_view name, std::string_view value) {
    const auto result = headers.append(name, value);
    assert(result);
    (void)result;
}

StoredResponseTimes sample_times() {
    StoredResponseTimes times;
    times.request_time = 1000;
    times.response_time = 1002;
    times.now = 1010;
    times.date = 1000;
    return times;
}

void test_fresh_and_stale() {
    Headers request;
    Headers response;
    add(response, "Cache-Control", "max-age=60");
    add(response, "Age", "12");
    add(response, "ETag", "W/\"version-1\"");
    auto times = sample_times();
    auto decision = decide_cache_freshness("GET", request, response, times);
    assert(decision.action == CacheAction::reuse);
    assert(decision.may_store);
    assert(decision.freshness.lifetime == 60);
    assert(decision.freshness.current_age == 22);
    assert(decision.freshness.freshness_remaining == 38);
    assert(!decision.condition);

    times.now = 1050;
    decision = decide_cache_freshness("HEAD", request, response, times);
    assert(decision.action == CacheAction::revalidate);
    assert(!decision.freshness.fresh);
    assert(decision.condition);
    assert(decision.condition->name == "If-None-Match");
    assert(decision.condition->value == "W/\"version-1\"");
}

void test_request_and_response_controls() {
    Headers request;
    Headers response;
    add(request, "Cache-Control", "no-cache");
    add(response, "Cache-Control", "max-age=120, immutable");
    add(response, "ETag", "\"v2\"");
    auto decision = decide_cache_freshness("GET", request, response, sample_times());
    assert(decision.action == CacheAction::revalidate);
    assert(decision.condition && decision.condition->value == "\"v2\"");

    Headers prohibited;
    add(prohibited, "Cache-Control", "no-store");
    decision = decide_cache_freshness("GET", Headers{}, prohibited, sample_times());
    assert(decision.action == CacheAction::bypass && !decision.may_store);
    decision = decide_cache_freshness("GET", prohibited, response, sample_times());
    assert(decision.action == CacheAction::bypass && !decision.may_store);
    decision = decide_cache_freshness("POST", Headers{}, response, sample_times());
    assert(decision.action == CacheAction::bypass);
}

void test_request_freshness_limits() {
    Headers response;
    add(response, "Cache-Control", "max-age=60, immutable");
    add(response, "Age", "12");
    add(response, "ETag", "\"v3\"");
    const auto times = sample_times(); // Current age 22, remaining freshness 38.

    Headers at_limit;
    add(at_limit, "Cache-Control", "max-age=22, MIN-FRESH=38");
    auto decision = decide_cache_freshness("GET", at_limit, response, times);
    assert(decision.action == CacheAction::reuse);
    assert(!decision.freshness.requires_revalidation);
    assert(decision.freshness.immutable);

    Headers too_old;
    add(too_old, "Cache-Control", "max-age=21");
    decision = decide_cache_freshness("GET", too_old, response, times);
    assert(decision.action == CacheAction::revalidate && decision.may_store);
    assert(decision.freshness.requires_revalidation && !decision.freshness.fresh);
    assert(decision.condition && decision.condition->name == "If-None-Match");
    assert(decision.condition->value == "\"v3\"");

    Headers insufficient;
    add(insufficient, "Cache-Control", "min-fresh=39");
    decision = decide_cache_freshness("HEAD", insufficient, response, times);
    assert(decision.action == CacheAction::revalidate);
    assert(decision.freshness.requires_revalidation && !decision.freshness.fresh);
    assert(decision.condition && decision.condition->value == "\"v3\"");

    Headers loose;
    add(loose, "Cache-Control", "max-age=23, min-fresh=37");
    decision = decide_cache_freshness("GET", loose, response, times);
    assert(decision.action == CacheAction::reuse);

    Headers no_validator;
    add(no_validator, "Cache-Control", "max-age=60");
    add(no_validator, "Age", "12");
    decision = decide_cache_freshness("GET", too_old, no_validator, times);
    assert(decision.action == CacheAction::fetch && !decision.condition);
    assert(decision.freshness.requires_revalidation && decision.may_store);
    decision = decide_cache_freshness("GET", insufficient, no_validator, times);
    assert(decision.action == CacheAction::fetch && !decision.condition);
    assert(decision.freshness.requires_revalidation);

    auto expired = times;
    expired.now = 1048; // Age equals lifetime.
    Headers zero_min;
    add(zero_min, "Cache-Control", "min-fresh=0, max-age=60");
    decision = decide_cache_freshness("GET", zero_min, response, expired);
    assert(decision.freshness.current_age == 60);
    assert(decision.freshness.freshness_remaining == 0);
    assert(decision.action == CacheAction::revalidate && !decision.freshness.fresh);

    Headers zero_age;
    add(zero_age, "Cache-Control", "max-age=0");
    decision = decide_cache_freshness("GET", zero_age, response, times);
    assert(decision.action == CacheAction::revalidate && decision.freshness.requires_revalidation);
    StoredResponseTimes immediate;
    Headers zero_response;
    add(zero_response, "Cache-Control", "max-age=60");
    decision = decide_cache_freshness("GET", zero_age, zero_response, immediate);
    assert(decision.freshness.current_age == 0 && decision.action == CacheAction::reuse);
}

void test_min_fresh_parsing() {
    auto parsed = parse_cache_control("Min-Fresh=\"0038\", min-fresh=38, max-age=0");
    assert(parsed && parsed.value->has(CacheDirectiveKind::min_fresh));
    assert(parsed.value->delta(CacheDirectiveKind::min_fresh) == 38);
    assert(parsed.value->delta(CacheDirectiveKind::max_age) == 0);

    for (const auto value : {"min-fresh", "min-fresh=-1", "min-fresh=abc",
                             "min-fresh=\"\"", "min-fresh=1.5",
                             "min-fresh=18446744073709551616"}) {
        Headers request;
        add(request, "Cache-Control", value);
        const auto decision = decide_cache_freshness("GET", request, Headers{}, sample_times());
        assert(decision.action == CacheAction::bypass);
        assert(decision.error == CacheDecisionError::invalid_request_policy);
    }
    parsed = parse_cache_control("min-fresh=1, min-fresh=2");
    assert(!parsed && parsed.error == CacheDirectiveError::conflicting_delta_seconds);
    Headers split;
    add(split, "Cache-Control", "min-fresh=1");
    add(split, "Cache-Control", "MIN-FRESH=2");
    auto combined = parse_cache_control(split);
    assert(!combined && combined.error == CacheDirectiveError::conflicting_delta_seconds);
    auto decision = decide_cache_freshness("GET", split, Headers{}, sample_times());
    assert(decision.error == CacheDecisionError::invalid_request_policy);
    Headers equal;
    add(equal, "Cache-Control", "min-fresh=1");
    add(equal, "Cache-Control", "MIN-FRESH=01");
    combined = parse_cache_control(equal);
    assert(combined && combined.value->delta(CacheDirectiveKind::min_fresh) == 1);
}

void test_age_calculation() {
    Headers response;
    add(response, "Cache-Control", "max-age=1000");
    add(response, "Age", "5");
    add(response, "ETag", "\"age\"");
    auto times = sample_times();
    times.date = 980;
    times.now = 1100;
    auto decision = decide_cache_freshness("GET", Headers{}, response, times);
    assert(decision.freshness.current_age == 120); // max(22, 5+2) + 98
    assert(decision.freshness.freshness_remaining == 880);
    Headers request;
    add(request, "Cache-Control", "max-age=119");
    decision = decide_cache_freshness("GET", request, response, times);
    assert(decision.action == CacheAction::revalidate && decision.freshness.requires_revalidation);

    times.date = 800;
    times.now = 1002;
    decision = decide_cache_freshness("GET", Headers{}, response, times);
    assert(decision.freshness.current_age == 202); // Apparent age dominates delay.
    times.date = 2000;
    times.now = 1010;
    decision = decide_cache_freshness("GET", Headers{}, response, times);
    assert(decision.freshness.current_age == 15); // Future Date contributes zero.

    CacheFreshnessInput direct;
    direct.now = 100;
    direct.date = 90;
    direct.age = 12;
    const auto policy = parse_cache_control("max-age=100");
    assert(policy);
    auto freshness = calculate_cache_freshness(*policy.value, direct);
    assert(freshness.current_age == 12);
    direct.response_time = 95;
    direct.request_time = 93;
    direct.age = std::numeric_limits<std::uint64_t>::max();
    freshness = calculate_cache_freshness(*policy.value, direct);
    assert(freshness.current_age == std::numeric_limits<std::uint64_t>::max());
    direct.age = std::numeric_limits<std::uint64_t>::max() - 3;
    freshness = calculate_cache_freshness(*policy.value, direct);
    assert(freshness.current_age == std::numeric_limits<std::uint64_t>::max());
}

void test_expiration_and_validators() {
    Headers response;
    add(response, "Last-Modified", "Thu, 01 Jan 1970 00:15:00 GMT");
    add(response, "ETag", "invalid");
    auto times = sample_times();
    times.expires = 1005;
    times.last_modified = 900;
    auto decision = decide_cache_freshness("GET", Headers{}, response, times);
    assert(decision.freshness.lifetime == 5);
    assert(decision.action == CacheAction::revalidate);
    assert(decision.condition && decision.condition->name == "If-Modified-Since");
    assert(decision.condition->value == "Thu, 01 Jan 1970 00:15:00 GMT");
    times.last_modified.reset();
    decision = decide_cache_freshness("GET", Headers{}, response, times);
    assert(decision.action == CacheAction::fetch && !decision.condition);

    Headers explicit_age;
    add(explicit_age, "Cache-Control", "max-age=100");
    decision = decide_cache_freshness("GET", Headers{}, explicit_age, times);
    assert(decision.freshness.lifetime == 100);
    assert(decision.action == CacheAction::reuse);
}

void test_invalid_inputs() {
    Headers response;
    add(response, "Age", "-1");
    auto decision = decide_cache_freshness("GET", Headers{}, response, sample_times());
    assert(decision.error == CacheDecisionError::invalid_age);
    assert(decision.action == CacheAction::bypass);

    Headers duplicates;
    add(duplicates, "Age", "1");
    add(duplicates, "Age", "2");
    decision = decide_cache_freshness("GET", Headers{}, duplicates, sample_times());
    assert(decision.error == CacheDecisionError::invalid_age);

    Headers bad_policy;
    add(bad_policy, "Cache-Control", "max-age=abc");
    decision = decide_cache_freshness("GET", bad_policy, Headers{}, sample_times());
    assert(decision.error == CacheDecisionError::invalid_request_policy);
    decision = decide_cache_freshness("GET", Headers{}, bad_policy, sample_times());
    assert(decision.error == CacheDecisionError::invalid_response_policy);

    auto times = sample_times();
    times.now = 1001;
    decision = decide_cache_freshness("GET", Headers{}, Headers{}, times);
    assert(decision.error == CacheDecisionError::invalid_timestamps);
}

void test_owned_condition() {
    CacheDecision decision;
    {
        Headers response;
        add(response, "Cache-Control", "no-cache");
        add(response, "ETag", "\"owned\"");
        decision = decide_cache_freshness("GET", Headers{}, response, sample_times());
    }
    assert(decision.action == CacheAction::revalidate);
    assert(decision.condition && decision.condition->value == "\"owned\"");
}

} // namespace

int main() {
    test_fresh_and_stale();
    test_request_and_response_controls();
    test_request_freshness_limits();
    test_min_fresh_parsing();
    test_age_calculation();
    test_expiration_and_validators();
    test_invalid_inputs();
    test_owned_condition();
}
