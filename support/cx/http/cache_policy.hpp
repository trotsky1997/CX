#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "headers.hpp"
#endif

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::http {

enum class CacheDirectiveError {
    too_large,
    too_many_directives,
    invalid_syntax,
    invalid_delta_seconds,
    conflicting_delta_seconds,
};

enum class CacheDirectiveKind {
    no_cache,
    no_store,
    max_age,
    s_maxage,
    must_revalidate,
    immutable,
    extension,
    min_fresh,
};

struct CacheDirective {
    CacheDirectiveKind kind = CacheDirectiveKind::extension;
    std::string name;
    std::optional<std::string> value;
    std::optional<std::uint64_t> delta_seconds;
};

struct CacheControl {
    std::vector<CacheDirective> directives;
    bool has(CacheDirectiveKind kind) const noexcept;
    std::optional<std::uint64_t> delta(CacheDirectiveKind kind) const noexcept;
};

template<class T>
struct CacheDirectiveParse {
    std::optional<T> value;
    CacheDirectiveError error = CacheDirectiveError::invalid_syntax;
    explicit operator bool() const noexcept { return value.has_value(); }
};

inline constexpr std::size_t max_cache_control_bytes = 8192;
inline constexpr std::size_t max_cache_directives = 128;

CacheDirectiveParse<CacheControl> parse_cache_control(std::string_view value);
CacheDirectiveParse<CacheControl> parse_cache_control(const Headers& headers);

enum class CacheUse { request, response };

struct CacheFreshnessInput {
    CacheUse use = CacheUse::response;
    // All times are Unix epoch seconds. The caller owns HTTP-date parsing.
    std::uint64_t now = 0;
    std::optional<std::uint64_t> date;
    std::optional<std::uint64_t> age;
    std::optional<std::uint64_t> request_time;
    std::optional<std::uint64_t> response_time;
    std::optional<std::uint64_t> heuristic_lifetime;
};

struct CacheFreshness {
    std::uint64_t lifetime = 0;
    std::uint64_t current_age = 0;
    std::uint64_t freshness_remaining = 0;
    bool cacheable = true;
    bool fresh = false;
    bool requires_revalidation = false;
    bool immutable = false;
};

// request_policy is the request's Cache-Control; response_policy is the
// stored response's Cache-Control. Explicit times keep this function pure.
CacheFreshness calculate_cache_freshness(const CacheControl& response_policy,
                                         const CacheFreshnessInput& input,
                                         const CacheControl* request_policy = nullptr) noexcept;

} // namespace cx::http
