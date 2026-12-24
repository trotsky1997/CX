// SPDX-License-Identifier: Apache-2.0
#include <cx/api/cors.hpp>
#include <cx/http/url.hpp>
#include <algorithm>
#include <string_view>
#include <utility>

namespace cx::api {
namespace {

using cx::http::Headers;
using cx::http::Request;
using cx::http::Response;

char lower(char c) noexcept { return cx::http::detail::ascii_lower(c); }
bool iequal(std::string_view a, std::string_view b) noexcept {
    return cx::http::detail::ascii_iequals(a, b);
}
std::string lowercase(std::string_view value) {
    std::string result(value);
    for (auto& c : result) c = lower(c);
    return result;
}
std::string_view trim(std::string_view value) noexcept {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
    return value;
}
bool token(std::string_view value) noexcept {
    return cx::http::detail::is_valid_header_name(value);
}
bool contains(const std::vector<std::string>& values, std::string_view value) {
    return std::ranges::any_of(values, [&](const std::string& item) { return item == value; });
}
bool contains_case_insensitive(const std::vector<std::string>& values, std::string_view value) {
    return std::ranges::any_of(values, [&](const std::string& item) { return iequal(item, value); });
}
std::string joined(const std::vector<std::string>& values) {
    std::string result;
    for (const auto& value : values) {
        if (!result.empty()) result += ", ";
        result += value;
    }
    return result;
}

// Url supplies the real CoreHTTP authority parser. The extra lexical boundary
// excludes URL paths, userinfo and lists: an Origin is a single serialized
// origin rather than a URL to be resolved or fetched.
std::optional<std::string> origin(std::string_view value) {
    if (value == "null") return std::string(value);
    const auto separator = value.find("://");
    if (separator == value.npos || value.find_first_of("/?#@,\\", separator + 3) != value.npos)
        return std::nullopt;
    auto text = cx::TextView::check(value);
    if (!text) return std::nullopt;
    auto url = cx::http::Url::parse(*text);
    if (!url) return std::nullopt;
    std::string result(url->scheme());
    result += "://";
    result += url->host();
    const auto default_port = url->secure() ? 443 : 80;
    if (url->port() != default_port) {
        result += ':';
        result += std::to_string(url->port());
    }
    return result;
}

struct Policy {
    CorsOptions options;
    std::vector<std::string> origins;
    std::optional<std::string> resource;
};

std::expected<void, CorsError> normalize_names(std::vector<std::string>& values,
                                              std::string_view field, bool methods) {
    std::vector<std::string> normalized;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto& value = values[i];
        if (!token(value) || value == "*") {
            return std::unexpected(CorsError{
                methods ? CorsErrorCode::invalid_method : CorsErrorCode::invalid_header,
                std::string(field) + '[' + std::to_string(i) + ']',
                methods ? "expected an explicit HTTP method token" : "expected an explicit HTTP header name"});
        }
        auto name = methods ? value : lowercase(value);
        if (!contains(normalized, name)) normalized.push_back(std::move(name));
    }
    values = std::move(normalized);
    return {};
}

// Comma-list parsing follows the field's token grammar; Origin and requested
// method are deliberately not parsed as lists. Duplicate header names collapse.
bool append_tokens(std::string_view value, std::vector<std::string>& out) {
    while (true) {
        const auto comma = value.find(',');
        const auto item = trim(value.substr(0, comma));
        if (!item.empty()) {
            if (!token(item)) return false;
            if (!contains_case_insensitive(out, item)) out.emplace_back(item);
        }
        if (comma == value.npos) return true;
        value.remove_prefix(comma + 1);
    }
}

bool merge_vary(Headers& headers, bool preflight) {
    std::vector<std::string> names;
    for (const auto value : headers.all("Vary")) {
        if (!append_tokens(value, names)) return false;
    }
    // A wildcard already covers every input; replacing it with a finite list
    // would change the downstream cache policy.
    if (contains(names, "*")) return headers.set("Vary", "*").has_value();
    const auto add = [&](std::string_view name) {
        if (!contains_case_insensitive(names, name)) names.emplace_back(name);
    };
    add("Origin");
    if (preflight) {
        add("Access-Control-Request-Method");
        add("Access-Control-Request-Headers");
    }
    return headers.set("Vary", joined(names)).has_value();
}

void erase_grants(Headers& headers) {
    // Do not retain an unrelated handler's grant on a rejected request.
    std::vector<std::string> names;
    for (const auto& entry : headers.entries()) {
        if (entry.name.size() >= 15 && iequal(std::string_view(entry.name).substr(0, 15), "Access-Control-"))
            names.push_back(entry.name);
    }
    for (const auto& name : names) headers.erase(name);
}

Response failure(unsigned status, bool preflight) {
    Response response;
    response.status = status;
    response.reason = status == 400 ? "Bad Request" : status == 403 ? "Forbidden" : "Internal Server Error";
    const std::string_view message = status == 400 ? "Invalid CORS request\n" :
        status == 403 ? "Cross-origin request is not allowed\n" : "Unable to apply CORS response policy\n";
    for (const char c : message) response.body.push_back(static_cast<std::byte>(c));
    static_cast<void>(response.headers.set("Content-Type", "text/plain; charset=utf-8"));
    static_cast<void>(merge_vary(response.headers, preflight));
    return response;
}

Response without_grant(Response response, bool preflight = false) {
    erase_grants(response.headers);
    if (!merge_vary(response.headers, preflight)) return failure(500, preflight);
    return response;
}

Response grant(Response response, const Policy& policy, std::string_view request_origin,
               bool preflight, const std::vector<std::string>& requested_headers = {},
               std::string_view requested_method = {}) {
    erase_grants(response.headers);
    auto& headers = response.headers;
    if (!merge_vary(headers, preflight) ||
        !headers.set("Access-Control-Allow-Origin", policy.options.allow_any_origin ? "*" : request_origin))
        return failure(500, preflight);
    if (policy.options.allow_credentials && !headers.set("Access-Control-Allow-Credentials", "true"))
        return failure(500, preflight);
    if (preflight) {
        if (!headers.set("Access-Control-Allow-Methods", requested_method)) return failure(500, true);
        if (!requested_headers.empty() && !headers.set("Access-Control-Allow-Headers", joined(requested_headers)))
            return failure(500, true);
        if (policy.options.max_age_seconds &&
            !headers.set("Access-Control-Max-Age", std::to_string(*policy.options.max_age_seconds)))
            return failure(500, true);
    } else if (!policy.options.expose_headers.empty() &&
               !headers.set("Access-Control-Expose-Headers", joined(policy.options.expose_headers))) {
        return failure(500, false);
    }
    return response;
}

Response apply(const Policy& policy, const Request& request, const cx::http::Handler& next) {
    const auto origins = request.headers.all("Origin");
    const auto methods = request.headers.all("Access-Control-Request-Method");
    const bool preflight = request.method == "OPTIONS" && !origins.empty() && !methods.empty();
    if (origins.empty()) return without_grant(next(request));
    if (origins.size() != 1) return failure(400, preflight);
    const auto raw_origin = trim(origins.front());
    const auto parsed_origin = origin(raw_origin);
    if (!parsed_origin) return failure(400, preflight);

    // An Origin on a same-origin POST is legitimate. Only an explicit trusted
    // resource origin can establish this relationship here.
    if (policy.resource && *policy.resource == *parsed_origin) return without_grant(next(request));
    const bool origin_allowed = policy.options.allow_any_origin || contains(policy.origins, *parsed_origin);
    if (preflight) {
        if (methods.size() != 1 || !token(trim(methods.front())) || trim(methods.front()) == "*")
            return failure(400, true);
        const auto method = trim(methods.front());
        std::vector<std::string> headers;
        const auto header_fields = request.headers.all("Access-Control-Request-Headers");
        for (const auto field : header_fields) {
            if (!append_tokens(field, headers)) return failure(400, true);
        }
        if (!header_fields.empty() && headers.empty()) return failure(400, true);
        for (auto& header : headers) header = lowercase(header);
        if (contains(headers, "*")) return failure(400, true);
        if (!origin_allowed || !contains(policy.options.allowed_methods, method) ||
            !std::ranges::all_of(headers, [&](const std::string& header) {
                return contains(policy.options.allowed_headers, header);
            })) return failure(403, true);
        Response response;
        response.status = 204;
        response.reason = "No Content";
        return grant(std::move(response), policy, raw_origin, true, headers, method);
    }
    if (!origin_allowed || !contains(policy.options.allowed_methods, request.method)) {
        if (policy.options.rejected_requests == CorsRejection::forbidden) return failure(403, false);
        return without_grant(next(request));
    }
    return grant(next(request), policy, raw_origin, false);
}

} // namespace

std::expected<cx::http::Middleware, CorsError> cors(CorsOptions options) {
    if (options.rejected_requests != CorsRejection::omit_headers && options.rejected_requests != CorsRejection::forbidden) {
        return std::unexpected(CorsError{CorsErrorCode::invalid_configuration, "rejected_requests",
            "expected omit_headers or forbidden"});
    }
    if (options.allow_any_origin && options.allow_credentials) {
        return std::unexpected(CorsError{CorsErrorCode::invalid_configuration, "allow_credentials",
            "credentials require explicit origins; allow_any_origin cannot be combined with credentials"});
    }
    if (options.allow_any_origin && !options.allowed_origins.empty()) {
        return std::unexpected(CorsError{CorsErrorCode::invalid_configuration, "allowed_origins",
            "choose explicit allowed origins or allow_any_origin"});
    }
    if (auto result = normalize_names(options.allowed_methods, "allowed_methods", true); !result)
        return std::unexpected(result.error());
    if (auto result = normalize_names(options.allowed_headers, "allowed_headers", false); !result)
        return std::unexpected(result.error());
    if (auto result = normalize_names(options.expose_headers, "expose_headers", false); !result)
        return std::unexpected(result.error());
    Policy policy;
    for (std::size_t i = 0; i < options.allowed_origins.size(); ++i) {
        auto parsed = origin(options.allowed_origins[i]);
        if (!parsed) return std::unexpected(CorsError{CorsErrorCode::invalid_origin,
            "allowed_origins[" + std::to_string(i) + ']', "expected a serialized HTTP(S) origin or explicit null"});
        if (!contains(policy.origins, *parsed)) policy.origins.push_back(std::move(*parsed));
    }
    if (options.resource_origin) {
        auto parsed = origin(*options.resource_origin);
        if (!parsed || *parsed == "null") return std::unexpected(CorsError{CorsErrorCode::invalid_origin,
            "resource_origin", "expected a trusted serialized HTTP(S) origin"});
        policy.resource = std::move(*parsed);
    }
    policy.options = std::move(options);
    return cx::http::Middleware([policy = std::move(policy)](const Request& request, const cx::http::Handler& next) {
        return apply(policy, request, next);
    });
}

} // namespace cx::api
