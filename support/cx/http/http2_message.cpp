// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_message.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>

namespace cx::http {
namespace {
using Code = Http2MessageErrorCode;
using ResultVoid = Http2MessageResult<void>;

std::unexpected<Http2MessageError> fail(Code code, std::size_t index) {
    return std::unexpected(Http2MessageError{code, index});
}

bool alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
bool digit(char c) { return c >= '0' && c <= '9'; }
char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}
std::string lowercase(std::string_view s) {
    std::string result(s);
    for (char& c : result) c = lower(c);
    return result;
}
bool equal_ci(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
}
bool token_char(char c) {
    return alpha(c) || digit(c) ||
        std::string_view("!#$%&'*+-.^_`|~").find(c) != std::string_view::npos;
}
bool token(std::string_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), token_char);
}
bool lower_name(std::string_view s) {
    return token(s) && std::none_of(s.begin(), s.end(), [](char c) {
        return c >= 'A' && c <= 'Z';
    });
}
bool valid_value(std::string_view s) {
    if (!s.empty() && (s.front() == ' ' || s.front() == '\t' ||
                        s.back() == ' ' || s.back() == '\t')) return false;
    return std::none_of(s.begin(), s.end(), [](unsigned char c) {
        return (c < 0x20 && c != '\t') || c == 0x7f;
    });
}
std::string_view trim_ows(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}
bool connection_specific(std::string_view name) {
    return equal_ci(name, "connection") || equal_ci(name, "proxy-connection") ||
        equal_ci(name, "keep-alive") || equal_ci(name, "transfer-encoding") ||
        equal_ci(name, "upgrade") || equal_ci(name, "http2-settings");
}
bool valid_scheme(std::string_view s) {
    if (s.empty() || !alpha(s.front())) return false;
    return std::all_of(s.begin() + 1, s.end(), [](char c) {
        return alpha(c) || digit(c) || c == '+' || c == '-' || c == '.';
    });
}
bool valid_path(std::string_view s, std::string_view method) {
    if (s == "*") return method == "OPTIONS";
    if (s.empty() || s.front() != '/') return false;
    return std::none_of(s.begin(), s.end(), [](unsigned char c) {
        return c <= 0x20 || c == 0x7f || c == '#';
    });
}
// Check authority structure without interpreting DNS names or resolving hosts.
// Bracketed IP literals are kept intact. An explicit port must be decimal.
bool valid_authority(std::string_view s) {
    if (s.empty()) return false;
    for (unsigned char c : s)
        if (c <= 0x20 || c == 0x7f || c == '@' || c == '/' || c == '?' || c == '#' || c == '\\')
            return false;
    std::string_view port;
    if (s.front() == '[') {
        auto end = s.find(']');
        if (end == std::string_view::npos || end == 1) return false;
        if (s.substr(1, end - 1).find_first_of("[]") != std::string_view::npos) return false;
        auto rest = s.substr(end + 1);
        if (rest.empty()) return true;
        if (rest.front() != ':') return false;
        port = rest.substr(1);
    } else {
        auto colon = s.find(':');
        auto host = s.substr(0, colon);
        if (host.empty() || host.find_first_of("[]") != std::string_view::npos) return false;
        if (colon == std::string_view::npos) return true;
        port = s.substr(colon + 1);
    }
    return !port.empty() && std::all_of(port.begin(), port.end(), digit);
}

// RFC 9110 permits a recipient to accept repeated identical decimal lengths,
// including a comma-separated combination. Compare numeric values safely.
ResultVoid add_length(std::string_view value, std::optional<std::uint64_t>& length,
                      std::size_t index) {
    for (;;) {
        auto comma = value.find(',');
        auto part = trim_ows(value.substr(0, comma));
        if (part.empty()) return fail(Code::invalid_content_length, index);
        std::uint64_t n = 0;
        for (char c : part) {
            if (!digit(c)) return fail(Code::invalid_content_length, index);
            auto d = static_cast<unsigned>(c - '0');
            if (n > (std::numeric_limits<std::uint64_t>::max() - d) / 10)
                return fail(Code::invalid_content_length, index);
            n = n * 10 + d;
        }
        if (length && *length != n) return fail(Code::conflicting_content_length, index);
        length = n;
        if (comma == std::string_view::npos) return {};
        value.remove_prefix(comma + 1);
    }
}

ResultVoid add_connection_options(std::string_view value, std::vector<std::string>& names,
                                  std::size_t index) {
    for (;;) {
        auto comma = value.find(',');
        auto part = trim_ows(value.substr(0, comma));
        if (!token(part)) return fail(Code::invalid_connection_option, index);
        names.push_back(lowercase(part));
        if (comma == std::string_view::npos) return {};
        value.remove_prefix(comma + 1);
    }
}
} // namespace

Http2MessageResult<Http2Request>
request_from_http2(std::span<const hpack::Field> fields, std::span<const std::byte> body) {
    Http2Request result;
    result.request.version = "HTTP/2.0";
    std::optional<std::string_view> method, path, scheme, authority, host;
    std::optional<std::uint64_t> length;
    std::size_t length_index = fields.size();
    bool regular = false;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto& f = fields[i];
        std::string_view name = f.name, value = f.value;
        if (!valid_value(value)) return fail(Code::invalid_value, i);
        if (!name.empty() && name.front() == ':') {
            if (regular) return fail(Code::pseudo_header_order, i);
            std::optional<std::string_view>* slot = nullptr;
            if (name == ":method") slot = &method;
            else if (name == ":path") slot = &path;
            else if (name == ":scheme") slot = &scheme;
            else if (name == ":authority") slot = &authority;
            else if (name == ":protocol") return fail(Code::unsupported_connect, i);
            else return fail(Code::unknown_pseudo_header, i);
            if (*slot) return fail(Code::duplicate_pseudo_header, i);
            *slot = value;
            if (name == ":method" && value == "CONNECT") return fail(Code::unsupported_connect, i);
            continue;
        }
        regular = true;
        if (!lower_name(name)) return fail(Code::invalid_name, i);
        if (connection_specific(name)) return fail(Code::connection_specific_header, i);
        if (name == "te" && !equal_ci(value, "trailers")) return fail(Code::invalid_te, i);
        if (name == "host") {
            if (host) return fail(Code::authority_mismatch, i);
            if (!valid_authority(value)) return fail(Code::invalid_authority, i);
            host = value;
        }
        if (name == "content-length") {
            auto parsed = add_length(value, length, i);
            if (!parsed) return std::unexpected(parsed.error());
            length_index = i;
        }
        auto appended = result.request.headers.append(name, value);
        if (!appended) return fail(Code::header_limit, i);
    }
    if (!method || !scheme || !path || (!authority && !host))
        return fail(Code::missing_pseudo_header, fields.size());
    if (!token(*method)) return fail(Code::invalid_method, fields.size());
    if (!valid_scheme(*scheme)) return fail(Code::invalid_scheme, fields.size());
    if (!valid_path(*path, *method)) return fail(Code::invalid_path, fields.size());
    if (authority && !valid_authority(*authority)) return fail(Code::invalid_authority, fields.size());
    if (authority && host && !equal_ci(*authority, *host))
        return fail(Code::authority_mismatch, fields.size());
    if (length && *length != body.size()) return fail(Code::content_length_mismatch, length_index);
    result.request.method = *method;
    result.request.target = *path;
    result.scheme = *scheme;
    result.authority = authority ? *authority : *host;
    if (!host) {
        auto appended = result.request.headers.append("host", result.authority);
        if (!appended) return fail(Code::header_limit, fields.size());
    }
    result.request.body.assign(body.begin(), body.end());
    return result;
}

Http2MessageResult<std::vector<hpack::Field>> response_to_http2(const Response& response) {
    auto headers = response.headers.entries();
    if (response.status < 100 || response.status > 599 || response.status == 101)
        return fail(Code::invalid_status, headers.size());
    std::vector<std::string> nominated;
    for (std::size_t i = 0; i < headers.size(); ++i) {
        if (equal_ci(headers[i].name, "connection")) {
            auto parsed = add_connection_options(headers[i].value, nominated, i);
            if (!parsed) return std::unexpected(parsed.error());
        }
    }
    std::vector<hpack::Field> fields;
    fields.push_back({":status", std::to_string(response.status)});
    std::optional<std::uint64_t> length;
    for (std::size_t i = 0; i < headers.size(); ++i) {
        const auto& h = headers[i];
        if (!token(h.name)) return fail(Code::invalid_name, i);
        auto name = lowercase(h.name);
        if (connection_specific(name) ||
            std::find(nominated.begin(), nominated.end(), name) != nominated.end()) continue;
        if (!valid_value(h.value)) return fail(Code::invalid_value, i);
        // TE is a request-only field.
        if (name == "te") continue;
        if (name == "content-length") {
            if (response.status < 200 || response.status == 204)
                return fail(Code::forbidden_content_length, i);
            auto parsed = add_length(h.value, length, i);
            if (!parsed) return std::unexpected(parsed.error());
        }
        fields.push_back({std::move(name), h.value});
    }
    return fields;
}

} // namespace cx::http
