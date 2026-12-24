#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#endif

#include "cx/http/cookie.hpp"
#include "cx/http/url.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::http {

// Limits apply to stored cookie names and values, plus their domain and path.
// max_age timestamps are measured in caller-supplied seconds; using the same
// time source for store() and cookie_header() keeps the jar deterministic.
struct CookieJarOptions {
    std::size_t max_cookies = 256;
    std::size_t max_bytes = 131072;
};

class CookieJar {
public:
    explicit CookieJar(CookieJarOptions options = {}) : options_(options) {}

    // Store a Set-Cookie value received from origin. A missing Domain makes
    // the cookie host-only. maxAge <= 0 removes the matching cookie.
    Result<void, CookieError> store(const Url& origin, const SetCookie& cookie,
                                    long long now_seconds);

    // Return the applicable cookies in descending path-length order, breaking
    // ties by creation order. Returns an empty string when none match.
    Result<std::string, CookieError> cookie_header(const Url& request,
                                                   long long now_seconds);

    std::size_t size() const noexcept { return cookies_.size(); }

private:
    struct StoredCookie {
        Cookie cookie;
        std::string domain;
        std::string path;
        bool host_only = true;
        bool secure = false;
        std::optional<long long> expires_at;
        std::size_t creation_order = 0;
        std::size_t bytes = 0;
    };

    CookieJarOptions options_;
    std::vector<StoredCookie> cookies_;
    std::size_t bytes_ = 0;
    std::size_t next_creation_order_ = 0;
};

} // namespace cx::http
