// SPDX-License-Identifier: Apache-2.0
#include "cache_freshness.hpp"

#include <charconv>
#include <system_error>
#include <utility>

namespace cx::http {
namespace {

std::string_view trim_ows(std::string_view value) noexcept {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t'))
        value.remove_prefix(1);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t'))
        value.remove_suffix(1);
    return value;
}

bool parse_age(std::string_view value, std::uint64_t& age) noexcept {
    value = trim_ows(value);
    if (value.empty()) return false;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), age);
    return result.ec == std::errc{} && result.ptr == value.data() + value.size();
}

CacheDecision bypass(CacheDecisionError error) {
    CacheDecision decision;
    decision.action = CacheAction::bypass;
    decision.error = error;
    return decision;
}

} // namespace

CacheDecision decide_cache_freshness(std::string_view method,
                                     const Headers& request_headers,
                                     const Headers& response_headers,
                                     const StoredResponseTimes& times) {
    if (method != "GET" && method != "HEAD")
        return bypass(CacheDecisionError::none);

    if (times.request_time > times.response_time || times.response_time > times.now)
        return bypass(CacheDecisionError::invalid_timestamps);

    auto request_policy = parse_cache_control(request_headers);
    if (!request_policy) return bypass(CacheDecisionError::invalid_request_policy);
    auto response_policy = parse_cache_control(response_headers);
    if (!response_policy) return bypass(CacheDecisionError::invalid_response_policy);

    std::optional<std::uint64_t> age;
    const auto age_fields = response_headers.all("Age");
    if (age_fields.size() > 1) return bypass(CacheDecisionError::invalid_age);
    if (!age_fields.empty()) {
        std::uint64_t parsed_age = 0;
        if (!parse_age(age_fields.front(), parsed_age))
            return bypass(CacheDecisionError::invalid_age);
        age = parsed_age;
    }

    CacheFreshnessInput input;
    input.use = CacheUse::response;
    input.now = times.now;
    input.date = times.date;
    input.age = age;
    input.request_time = times.request_time;
    input.response_time = times.response_time;
    input.heuristic_lifetime = times.heuristic_lifetime;

    // Expires supplies an explicit lifetime when no max-age is present.
    // A missing Date uses the response receipt time as the time origin.
    if (!response_policy.value->delta(CacheDirectiveKind::max_age) &&
        !response_policy.value->delta(CacheDirectiveKind::s_maxage) && times.expires) {
        const auto origin = times.date.value_or(times.response_time);
        input.heuristic_lifetime = *times.expires > origin ? *times.expires - origin : 0;
    }

    CacheDecision decision;
    decision.freshness = calculate_cache_freshness(*response_policy.value, input,
                                                  &*request_policy.value);
    decision.may_store = decision.freshness.cacheable &&
        !request_policy.value->has(CacheDirectiveKind::no_store);
    if (!decision.may_store) {
        decision.action = CacheAction::bypass;
        return decision;
    }
    if (decision.freshness.fresh && !decision.freshness.requires_revalidation) {
        decision.action = CacheAction::reuse;
        return decision;
    }

    // Prefer an entity tag. Reject ambiguous or malformed validators and
    // fall back to a caller-parsed Last-Modified date when available.
    const auto tags = response_headers.all("ETag");
    if (tags.size() == 1) {
        const auto tag = trim_ows(tags.front());
        if (parse_entity_tag(tag)) {
            decision.condition = Header{"If-None-Match", std::string(tag)};
            decision.action = CacheAction::revalidate;
            return decision;
        }
    }
    const auto modified = response_headers.all("Last-Modified");
    if (times.last_modified && modified.size() == 1) {
        const auto date = trim_ows(modified.front());
        if (!date.empty()) {
            decision.condition = Header{"If-Modified-Since", std::string(date)};
            decision.action = CacheAction::revalidate;
            return decision;
        }
    }
    decision.action = CacheAction::fetch;
    return decision;
}

} // namespace cx::http
