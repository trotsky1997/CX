// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi_client.hpp>

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::api {
namespace {

bool ascii_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
bool ascii_digit(char c) { return c >= '0' && c <= '9'; }
char ascii_lower(char c) { return c >= 'A' && c <= 'Z' ? char(c + ('a' - 'A')) : c; }
std::string lower(std::string s) {
    for (char& c : s) c = ascii_lower(c);
    return s;
}

// Three-digit octal escapes keep arbitrary metadata out of C++ syntax.
std::string literal(std::string_view s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += char(c);
        } else if (c >= 32 && c <= 126) {
            out += char(c);
        } else {
            out += '\\';
            out += char('0' + ((c >> 6) & 7));
            out += char('0' + ((c >> 3) & 7));
            out += char('0' + (c & 7));
        }
    }
    return out + '"';
}

std::string identifier(std::string_view s) {
    // The prefix also avoids keywords, leading digits and reserved identifiers.
    std::string out = "op";
    for (char c : s) {
        if (ascii_alpha(c) || ascii_digit(c)) out += c;
        else if (out.back() != '_') out += '_';
    }
    if (out.back() == '_') out.pop_back();
    return out;
}
bool json_media(std::string_view s) {
    auto semicolon = s.find(';');
    auto base = lower(std::string(s.substr(0, semicolon)));
    while (!base.empty() && (base.back() == ' ' || base.back() == '\t')) base.pop_back();
    return base == "application/json" ||
        (base.starts_with("application/") && base.size() > 17 && base.ends_with("+json"));
}
bool header_name(std::string_view s) {
    if (s.empty()) return false;
    constexpr std::string_view punctuation = "!#$%&'*+-.^_`|~";
    for (char c : s)
        if (!ascii_alpha(c) && !ascii_digit(c) && punctuation.find(c) == punctuation.npos)
            return false;
    return true;
}

struct Part {
    std::string text;
    std::optional<std::size_t> parameter;
};

constexpr std::string_view preamble = R"cpp(// SPDX-License-Identifier: Apache-2.0
// Generated from OpenAPI route metadata.
#pragma once
#include <cx/http/exchange.hpp>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>

namespace cx_generated {

// Scalar values are owned. Arrays and objects require explicit serialization
// by the caller and can be supplied as strings.
using Scalar = std::variant<std::string, std::int64_t, double, bool>;
// The caller supplies serialized JSON text.
struct JsonBody { std::string text; };
struct ResponseMedia { unsigned status; std::string_view media_type; };

namespace detail {
inline std::string encode(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~') {
            out += char(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}
inline std::optional<std::string> scalar_text(const Scalar& value) {
    return std::visit([](const auto& v) -> std::optional<std::string> {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, std::string>) return v;
        else if constexpr (std::is_same_v<T, bool>) return v ? "true" : "false";
        else {
            if constexpr (std::is_same_v<T, double>) {
                if (!std::isfinite(v)) return std::nullopt;
            }
            char buffer[128];
            auto result = std::to_chars(buffer, buffer + sizeof(buffer), v);
            if (result.ec != std::errc{}) return std::nullopt;
            return std::string(buffer, result.ptr);
        }
    }, value);
}
inline bool valid_header(std::string_view value) {
    for (unsigned char c : value)
        if ((c < 32 && c != '\t') || c == 127) return false;
    return true;
}
inline cx::http::ExchangeError invalid_request(std::string operation) {
    return {cx::http::ExchangeErrorCode::invalid_request, std::move(operation)};
}
inline void query(std::string& target, std::string_view name, std::string_view value) {
    target += target.find('?') == std::string::npos ? '?' : '&';
    target += encode(name);
    target += '=';
    target += encode(value);
}
} // namespace detail

class ApiClient {
    cx::http::Url base_;
    cx::http::ClientOptions options_;
public:
    explicit ApiClient(cx::http::Url base, cx::http::ClientOptions options = {})
        : base_(std::move(base)), options_(std::move(options)) {}
)cpp";

} // namespace

std::expected<OpenApiClientSource, OpenApiClientError>
openapi_client_source(std::span<const RouteSpec> routes) {
    std::string out(preamble);
    std::set<std::string> names;
    std::set<std::string> ids;
    for (const auto& route : routes) {
        if (!route.include_in_schema) continue;
        auto fail = [&](std::string detail) {
            return std::unexpected(OpenApiClientError{route.operation_id, std::move(detail)});
        };
        if (route.method != "GET" && route.method != "POST" &&
            route.method != "PUT" && route.method != "DELETE")
            return fail("Unsupported HTTP method: " + route.method);
        if (route.path.empty() || route.path.front() != '/' ||
            route.path.find_first_of("?#\r\n") != std::string::npos)
            return fail("Expected an absolute route path without query or fragment");
        if (!route.operation_id.empty() && !ids.insert(route.operation_id).second)
            return fail("Duplicate operation ID");
        if (route.request_body && !json_media(route.request_body->media_type))
            return fail("Unsupported request media type: " + route.request_body->media_type);

        std::string name = identifier(route.operation_id.empty()
            ? route.method + " " + route.path : route.operation_id);
        const std::string stem = name;
        for (std::size_t suffix = 2; !names.insert(name).second; ++suffix)
            name = stem + "_" + std::to_string(suffix);

        std::map<std::string, std::size_t> paths;
        std::set<std::pair<ParameterLocation, std::string>> parameters;
        for (std::size_t i = 0; i < route.parameters.size(); ++i) {
            const auto& p = route.parameters[i];
            if (p.name.empty()) return fail("Empty parameter name");
            if (p.location == ParameterLocation::cookie) return fail("Cookie parameters are unsupported");
            if (p.location != ParameterLocation::path && p.location != ParameterLocation::query &&
                p.location != ParameterLocation::header) return fail("Unsupported parameter location");
            if (p.location == ParameterLocation::header && !header_name(p.name))
                return fail("Invalid header name: " + p.name);
            auto key = p.location == ParameterLocation::header ? lower(p.name) : p.name;
            if (!parameters.emplace(p.location, key).second) return fail("Duplicate parameter: " + p.name);
            if (p.location == ParameterLocation::path) {
                if (!p.required) return fail("Path parameters must be required: " + p.name);
                paths.emplace(p.name, i);
            }
        }
        std::vector<Part> parts;
        std::set<std::size_t> used;
        std::size_t pos = 0;
        while (pos < route.path.size()) {
            auto open = route.path.find_first_of("{}", pos);
            if (open == std::string::npos) {
                parts.push_back({route.path.substr(pos), std::nullopt});
                break;
            }
            if (route.path[open] != '{') return fail("Unmatched path brace");
            if (open > pos) parts.push_back({route.path.substr(pos, open - pos), std::nullopt});
            auto close = route.path.find('}', open + 1);
            if (close == std::string::npos) return fail("Unmatched path brace");
            auto key = route.path.substr(open + 1, close - open - 1);
            auto it = paths.find(key);
            if (it == paths.end()) return fail("Missing path parameter: " + key);
            parts.push_back({{}, it->second});
            used.insert(it->second);
            pos = close + 1;
        }
        if (used.size() != paths.size()) return fail("Unused path parameter");
        // Colon-style router parameters need explicit OpenAPI path templates.
        for (std::size_t i = 0; i + 1 < route.path.size(); ++i)
            if (route.path[i] == '/' && route.path[i + 1] == ':')
                return fail("Use {name} for path parameter templates");

        std::size_t media_count = 0;
        for (const auto& response : route.responses) {
            if (response.status < 100 || response.status > 599) return fail("Invalid response status");
            if (response.body) ++media_count;
            media_count += response.additional_bodies.size();
        }
        out += "\n    inline static constexpr std::string_view id_" + name + " = " + literal(route.operation_id) + ";\n";
        out += "    inline static constexpr std::string_view request_media_" + name + " = " +
            literal(route.request_body ? route.request_body->media_type : "") + ";\n";
        out += "    inline static constexpr std::array<ResponseMedia, " + std::to_string(media_count) +
            "> responses_" + name + " = {{\n";
        for (const auto& response : route.responses) {
            auto emit = [&](const BodySpec& body) {
                out += "        {" + std::to_string(response.status) + ", " + literal(body.media_type) + "},\n";
            };
            if (response.body) emit(*response.body);
            for (const auto& body : response.additional_bodies) emit(body);
        }
        out += "    }};\n";
        out += "    cx::http::ResultPlaceholder " ;
        // The HTTP result alias is in namespace cx.
        out.resize(out.size() - std::string_view("    cx::http::ResultPlaceholder ").size());
        out += "    auto " + name + "(";
        bool first = true;
        auto arg = [&](std::string type, std::string arg_name) {
            if (!first) out += ", ";
            first = false;
            out += std::move(type) + " " + std::move(arg_name);
        };
        for (std::size_t i = 0; i < route.parameters.size(); ++i) {
            const auto& p = route.parameters[i];
            arg(p.required ? "Scalar" : "std::optional<Scalar>", "p" + std::to_string(i));
        }
        if (route.request_body)
            arg(route.request_body->required ? "JsonBody" : "std::optional<JsonBody>", "body");
        out += ") const -> decltype(cx::http::request(base_, cx::http::Request{}, options_)) {\n";
        out += "        cx::http::Request req;\n        req.method = " + literal(route.method) + ";\n        req.target.clear();\n";
        for (std::size_t i = 0; i < route.parameters.size(); ++i) {
            const auto& p = route.parameters[i];
            const auto n = std::to_string(i);
            out += "        std::optional<std::string> v" + n + ";\n";
            if (p.required) out += "        v" + n + " = detail::scalar_text(p" + n + ");\n";
            else out += "        if (p" + n + ") v" + n + " = detail::scalar_text(*p" + n + ");\n";
            out += "        if (" + (p.required ? std::string("true") : "p" + n + ".has_value()") +
                " && !v" + n + ") return std::unexpected(detail::invalid_request(" + literal(p.name) + "));\n";
        }
        for (const auto& part : parts) {
            if (part.parameter) out += "        req.target += detail::encode(*v" + std::to_string(*part.parameter) + ");\n";
            else out += "        req.target += " + literal(part.text) + ";\n";
        }
        for (std::size_t i = 0; i < route.parameters.size(); ++i) {
            const auto& p = route.parameters[i];
            const auto n = std::to_string(i);
            if (p.location == ParameterLocation::query)
                out += "        if (v" + n + ") detail::query(req.target, " + literal(p.name) + ", *v" + n + ");\n";
            if (p.location == ParameterLocation::header) {
                out += "        if (v" + n + ") {\n            if (!detail::valid_header(*v" + n +
                    ")) return std::unexpected(detail::invalid_request(" + literal(p.name) + "));\n";
                out += "            req.headers.set(" + literal(p.name) + ", *v" + n + ");\n        }\n";
            }
        }
        if (route.request_body) {
            if (!route.request_body->required) out += "        if (body) {\n";
            const std::string access = route.request_body->required ? "body.text" : "body->text";
            out += "        req.headers.set(\"Content-Type\", " + literal(route.request_body->media_type) + ");\n";
            out += "        for (unsigned char c : " + access + ") req.body.push_back(static_cast<std::byte>(c));\n";
            if (!route.request_body->required) out += "        }\n";
        }
        out += "        return cx::http::request(base_, std::move(req), options_);\n    }\n";
    }
    out += "};\n\n} // namespace cx_generated\n";
    return OpenApiClientSource{std::move(out)};
}

std::expected<OpenApiClientSource, OpenApiClientError>
openapi_client_source(const App& app) {
    return openapi_client_source(app.routes());
}

} // namespace cx::api
