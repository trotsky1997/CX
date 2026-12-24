#pragma once
// SPDX-License-Identifier: Apache-2.0

#include "cache_policy.hpp"
#include "conditions.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace cx::http {

// Times are Unix epoch seconds. The caller parses HTTP dates using its
// existing HTTP-date parser. An absent date means no usable date was supplied.
struct StoredResponseTimes {
    std::uint64_t request_time = 0;
    std::uint64_t response_time = 0;
    std::uint64_t now = 0;
    std::optional<std::uint64_t> date;
    std::optional<std::uint64_t> expires;
    std::optional<std::uint64_t> last_modified;
    std::optional<std::uint64_t> heuristic_lifetime;
};

enum class CacheAction {
    reuse,
    revalidate,
    fetch,
    bypass,
};

enum class CacheDecisionError {
    none,
    invalid_request_policy,
    invalid_response_policy,
    invalid_age,
    invalid_timestamps,
};

struct CacheDecision {
    CacheAction action = CacheAction::fetch;
    CacheDecisionError error = CacheDecisionError::none;
    CacheFreshness freshness{};
    bool may_store = false;
    // Owned request header. Present only for revalidation.
    std::optional<Header> condition;
};

// Decide whether a stored response can satisfy a GET or HEAD request.
// Other methods bypass this cache. The caller is responsible for selecting
// the correct stored variant and for handling the resulting response.
// request_headers contains the new request's headers; response_headers
// contains the stored response's headers. No network or clock is accessed.
CacheDecision decide_cache_freshness(std::string_view method,
                                     const Headers& request_headers,
                                     const Headers& response_headers,
                                     const StoredResponseTimes& times);

} // namespace cx::http
