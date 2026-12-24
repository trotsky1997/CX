// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/middleware.hpp>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace cx::api {

// A rejected ordinary cross-origin request can still reach the application,
// without a CORS grant, or be rejected before its handler. Invalid requests and
// rejected preflights never reach the handler under either policy.
enum class CorsRejection { omit_headers, forbidden };

struct CorsOptions {
    // HTTP(S) origins without a trailing slash, path, query or fragment. "null"
    // can be explicitly listed; it cannot establish a resource_origin.
    std::vector<std::string> allowed_origins;
    // HTTP methods are case-sensitive tokens. Headers are case-insensitive
    // names. No implicit methods, request headers or wildcard names are added.
    std::vector<std::string> allowed_methods;
    std::vector<std::string> allowed_headers;
    std::vector<std::string> expose_headers;
    // A trusted, application-supplied origin makes same-origin requests pass
    // through even when their method is absent from the cross-origin policy.
    // Host and forwarded request headers are never used to infer this value.
    std::optional<std::string> resource_origin;
    bool allow_any_origin = false;
    bool allow_credentials = false;
    std::optional<std::uint32_t> max_age_seconds;
    CorsRejection rejected_requests = CorsRejection::omit_headers;
};

enum class CorsErrorCode {
    invalid_origin,
    invalid_method,
    invalid_header,
    invalid_configuration
};

struct CorsError {
    CorsErrorCode code;
    std::string field;
    std::string detail;
};

// Build an owning CoreHTTP middleware for App::use(). Defaults grant no
// cross-origin access. This middleware owns response Access-Control-* fields;
// downstream fields cannot widen its policy. Register it before middleware
// whose returned responses must also carry the CORS policy.
std::expected<cx::http::Middleware, CorsError> cors(CorsOptions options = {});

} // namespace cx::api
