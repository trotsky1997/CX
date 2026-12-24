#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#endif

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::http {

enum class CookieError {
    invalid_name,
    invalid_value,
    invalid_attribute,
    too_many_cookies,
    too_many_bytes,
};

struct CookieOptions {
    std::size_t max_cookies = 128;
    std::size_t max_bytes = 65536;
};

struct Cookie {
    std::string name;
    std::string value;
};

// Parses a caller-provided Cookie header value. Pairs are retained in input
// order, including duplicate names. Lookup is explicit and returns the first.
class Cookies {
public:
    explicit Cookies(CookieOptions options = {}) : options_(options) {}

    Result<void, CookieError> parse(std::string_view value);
    std::optional<std::string_view> first(std::string_view name) const& noexcept;
    std::optional<std::string_view> first(std::string_view name) const&& = delete;
    std::vector<std::string_view> all(std::string_view name) const&;
    std::vector<std::string_view> all(std::string_view name) const&& = delete;
    std::span<const Cookie> entries() const& noexcept { return cookies_; }
    std::span<const Cookie> entries() const&& = delete;
    std::size_t size() const noexcept { return cookies_.size(); }

private:
    CookieOptions options_;
    std::vector<Cookie> cookies_;
    std::size_t bytes_ = 0;
};

enum class SameSite { unspecified, strict, lax, none };

struct SetCookie {
    std::string name;
    std::string value;
    std::optional<std::string> path;
    std::optional<std::string> domain;
    std::optional<long long> maxAge;
    bool secure = false;
    bool httpOnly = false;
    SameSite sameSite = SameSite::unspecified;
};

// Produces one deterministic Set-Cookie field value from caller-owned data.
Result<std::string, CookieError> serialize(const SetCookie& cookie);

} // namespace cx::http
