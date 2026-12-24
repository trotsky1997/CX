// SPDX-License-Identifier: Apache-2.0
#include <cx/api/bearer.hpp>

#include <algorithm>
#include <exception>
#include <string>
#include <string_view>
#include <utility>

namespace cx::api {
namespace {

bool is_token_char(unsigned char c) noexcept {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') || c == '-' || c == '.' || c == '_' ||
           c == '~' || c == '+' || c == '/' || c == '=';
}

bool valid_bearer_token(std::string_view value) noexcept {
    return !value.empty() && std::all_of(value.begin(), value.end(), [](char c) {
        return is_token_char(static_cast<unsigned char>(c));
    });
}

bool has_scope(const BearerPrincipal& principal, std::string_view wanted) {
    return std::any_of(principal.scopes.begin(), principal.scopes.end(),
                       [wanted](const std::string& scope) { return scope == wanted; });
}

cx::http::Response failure(unsigned status, std::string_view title,
                           std::string_view detail,
                           std::string_view challenge = {},
                           std::string_view scopes = {}) {
    cx::http::Response response;
    response.status = status;
    response.headers.set("Content-Type", "application/problem+json");
    if (!challenge.empty()) {
        response.headers.set("WWW-Authenticate", challenge);
    }
    if (!scopes.empty()) {
        response.headers.set("WWW-Authenticate",
                             std::string(challenge) + ", error=\"insufficient_scope\", scope=\"" +
                                 std::string(scopes) + "\"");
    }
    // Keep the body a valid, small RFC 7807 style JSON document without
    // reflecting credential material or resolver exception text.
    auto escape = [](std::string_view text) {
        std::string out;
        for (const unsigned char c : text) {
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c >= 0x20) out.push_back(static_cast<char>(c));
                    break;
            }
        }
        return out;
    };
    const auto body = "{\"type\":\"about:blank\",\"title\":\"" + escape(title) +
                    "\",\"status\":" + std::to_string(status) +
                    ",\"detail\":\"" + escape(detail) + "\"}";
    const auto bytes = std::as_bytes(std::span(body.data(), body.size()));
    response.body.assign(bytes.begin(), bytes.end());
    return response;
}

std::string join_scopes(const std::vector<std::string>& scopes) {
    std::string result;
    for (const auto& scope : scopes) {
        if (!result.empty()) result.push_back(' ');
        result += scope;
    }
    return result;
}

} // namespace

::cx::Result<cx::http::Middleware, cx::http::MiddlewareError>
bearer_middleware(BearerResolver resolver, BearerOptions options) {
    if (!resolver || !cx::http::detail::is_valid_header_value(options.challenge) ||
        options.challenge.empty()) {
        return std::unexpected(cx::http::MiddlewareError{
            cx::http::MiddlewareErrorCode::invalid_header, "bearer_middleware", 0, 0});
    }
    for (const auto& scope : options.required_scopes) {
        if (scope.empty() || scope.find_first_of(" \t\r\n\"\\") != std::string::npos) {
            return std::unexpected(cx::http::MiddlewareError{
                cx::http::MiddlewareErrorCode::invalid_header, "bearer_middleware", 0, 0});
        }
    }
    const std::string challenge = options.challenge;
    return cx::http::Middleware{
        [resolver = std::move(resolver), options = std::move(options), challenge](
            const cx::http::Request& request, const cx::http::Handler& next) -> cx::http::Response {
            const auto authorizations = request.headers.all("Authorization");
            if (authorizations.empty()) {
                return failure(401, "Unauthorized", "Bearer credentials are required.", challenge);
            }
            if (authorizations.size() != 1) return failure(401, "Unauthorized", "Multiple credentials are not supported.", challenge);
            const std::string_view value = authorizations.front();
            constexpr std::string_view scheme = "Bearer ";
            if (value.size() <= scheme.size() || !cx::http::detail::ascii_iequals(value.substr(0, scheme.size()), scheme) ||
                value.find_first_of(" \t", scheme.size()) != std::string_view::npos) {
                return failure(401, "Unauthorized", "The Authorization header is malformed.", challenge);
            }
            const std::string_view token = value.substr(scheme.size());
            if (!valid_bearer_token(token)) {
                return failure(401, "Unauthorized", "The bearer token is malformed.", challenge);
            }

            std::optional<BearerPrincipal> principal;
            try {
                principal = resolver(token);
            } catch (...) {
                return failure(500, "Internal Server Error", "Credential resolution failed.");
            }
            if (!principal) {
                const std::string invalid_challenge = challenge + ", error=\"invalid_token\"";
                return failure(401, "Unauthorized", "The bearer token is invalid.", invalid_challenge);
            }
            for (const auto& required : options.required_scopes) {
                if (!has_scope(*principal, required)) {
                    return failure(403, "Forbidden", "The principal lacks a required scope.",
                                   challenge, join_scopes(options.required_scopes));
                }
            }
            if (options.on_authenticated) {
                try {
                    options.on_authenticated(request, *principal);
                } catch (...) {
                    return failure(500, "Internal Server Error", "Authentication processing failed.");
                }
            }
            return next(request);
        }};
}

} // namespace cx::api
