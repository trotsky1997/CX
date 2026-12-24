// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#endif

namespace cx::http {
namespace detail {

inline std::string_view as_string_view(Bytes data) noexcept {
    if (data.empty()) {
        return {};
    }
    return std::string_view(reinterpret_cast<const char*>(data.data()), data.size());
}

inline constexpr char ascii_lower(unsigned char c) noexcept {
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c + ('a' - 'A'));
    }
    return static_cast<char>(c);
}

inline bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_lower(static_cast<unsigned char>(a[i])) !=
            ascii_lower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

inline constexpr bool is_digit(unsigned char c) noexcept {
    return c >= '0' && c <= '9';
}

inline constexpr bool is_alpha(unsigned char c) noexcept {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

inline constexpr bool is_ows(unsigned char c) noexcept {
    return c == ' ' || c == '\t';
}

inline constexpr bool is_vchar(unsigned char c) noexcept {
    return c >= 0x21u && c <= 0x7Eu;
}

inline constexpr bool is_obs_text(unsigned char c) noexcept {
    return c >= 0x80u;
}

inline constexpr bool is_tchar(unsigned char c) noexcept {
    if (is_alpha(c) || is_digit(c)) {
        return true;
    }
    switch (c) {
        case '!':
        case '#':
        case '$':
        case '%':
        case '&':
        case '\'':
        case '*':
        case '+':
        case '-':
        case '.':
        case '^':
        case '_':
        case '`':
        case '|':
        case '~':
            return true;
        default:
            return false;
    }
}

inline bool is_token(std::string_view sv) noexcept {
    if (sv.empty()) {
        return false;
    }
    for (char ch : sv) {
        if (!is_tchar(static_cast<unsigned char>(ch))) {
            return false;
        }
    }
    return true;
}

inline std::string_view trim_ows(std::string_view sv) noexcept {
    std::size_t begin = 0;
    while (begin < sv.size() && is_ows(static_cast<unsigned char>(sv[begin]))) {
        ++begin;
    }
    std::size_t end = sv.size();
    while (end > begin && is_ows(static_cast<unsigned char>(sv[end - 1]))) {
        --end;
    }
    return sv.substr(begin, end - begin);
}

inline bool is_valid_field_value(std::string_view value) noexcept {
    for (char ch : value) {
        const auto uc = static_cast<unsigned char>(ch);
        if (!is_ows(uc) && !is_vchar(uc) && !is_obs_text(uc)) {
            return false;
        }
    }
    return true;
}

inline bool is_valid_reason_phrase(std::string_view reason) noexcept {
    for (char ch : reason) {
        const auto uc = static_cast<unsigned char>(ch);
        if (!is_ows(uc) && !is_vchar(uc) && !is_obs_text(uc)) {
            return false;
        }
    }
    return true;
}

inline bool is_valid_http_version(std::string_view version) noexcept {
    return version == "HTTP/1.1" || version == "HTTP/1.0";
}

inline bool is_valid_port(std::string_view port_sv) noexcept {
    if (port_sv.empty() || port_sv.size() > 5) {
        return false;
    }
    unsigned value = 0;
    for (char ch : port_sv) {
        const auto uc = static_cast<unsigned char>(ch);
        if (!is_digit(uc)) {
            return false;
        }
        value = value * 10u + static_cast<unsigned>(uc - '0');
    }
    return value >= 1u && value <= 65535u;
}

inline bool is_valid_authority_form(std::string_view target) noexcept {
    if (target.empty()) {
        return false;
    }
    if (target.front() == '[') {
        const std::size_t close_bracket = target.find(']');
        if (close_bracket == std::string_view::npos || close_bracket <= 1) {
            return false;
        }
        if (close_bracket + 1 >= target.size() || target[close_bracket + 1] != ':') {
            return false;
        }
        return is_valid_port(target.substr(close_bracket + 2));
    }
    const std::size_t colon = target.find(':');
    if (colon == std::string_view::npos || colon == 0) {
        return false;
    }
    const std::string_view host = target.substr(0, colon);
    for (char ch : host) {
        if (ch == '/' || ch == '?' || ch == '@') {
            return false;
        }
    }
    return is_valid_port(target.substr(colon + 1));
}

inline bool is_valid_scheme(std::string_view scheme) noexcept {
    if (scheme.empty() || !is_alpha(static_cast<unsigned char>(scheme.front()))) {
        return false;
    }
    for (std::size_t i = 1; i < scheme.size(); ++i) {
        const auto uc = static_cast<unsigned char>(scheme[i]);
        if (!is_alpha(uc) && !is_digit(uc) && uc != '+' && uc != '-' && uc != '.') {
            return false;
        }
    }
    return true;
}

inline bool is_all_digits(std::string_view sv) noexcept {
    if (sv.empty()) {
        return false;
    }
    for (char ch : sv) {
        if (!is_digit(static_cast<unsigned char>(ch))) {
            return false;
        }
    }
    return true;
}

inline bool is_valid_request_target(std::string_view method, std::string_view target) noexcept {
    if (target.empty()) {
        return false;
    }
    for (char ch : target) {
        const auto uc = static_cast<unsigned char>(ch);
        if (!is_vchar(uc) || ch == '#') {
            return false;
        }
    }
    if (target == "*") {
        return method == "OPTIONS";
    }
    if (method == "CONNECT") {
        return is_valid_authority_form(target);
    }
    if (target.front() == '/') {
        return true;
    }
    const std::size_t colon = target.find(':');
    if (colon == std::string_view::npos || colon == 0) {
        return false;
    }
    const std::string_view scheme = target.substr(0, colon);
    const std::string_view rest = target.substr(colon + 1);
    if (!is_valid_scheme(scheme) || rest.empty()) {
        return false;
    }
    if (!rest.starts_with("//") && is_all_digits(rest)) {
        return false;
    }
    return true;
}

enum class LineStatus { ok, need_more, error };

struct LineResult {
    LineStatus status = LineStatus::need_more;
    std::string_view line;
    std::size_t next_pos = 0;
    ProtocolErrorCode error = ProtocolErrorCode::malformed_line;
};

inline LineResult read_crlf_line(std::string_view buf, std::size_t pos,
    std::size_t max_head_bytes, std::size_t max_line_bytes) noexcept {
    if (pos >= max_head_bytes) {
        return {LineStatus::error, {}, pos, ProtocolErrorCode::limit_exceeded};
    }
    const std::size_t scan_limit = std::min(buf.size(), max_head_bytes);
    for (std::size_t i = pos; i < scan_limit; ++i) {
        const char ch = buf[i];
        if (ch == '\0' || ch == '\n') {
            return {LineStatus::error, {}, pos, ProtocolErrorCode::malformed_line};
        }
        if (ch == '\r') {
            if (i - pos > max_line_bytes) {
                return {LineStatus::error, {}, pos, ProtocolErrorCode::limit_exceeded};
            }
            if (i + 1 >= max_head_bytes) {
                return {LineStatus::error, {}, pos, ProtocolErrorCode::limit_exceeded};
            }
            if (i + 1 >= buf.size()) {
                return {LineStatus::need_more, {}, pos, ProtocolErrorCode::malformed_line};
            }
            if (buf[i + 1] != '\n') {
                return {LineStatus::error, {}, pos, ProtocolErrorCode::malformed_line};
            }
            if (i + 2 > max_head_bytes) {
                return {LineStatus::error, {}, pos, ProtocolErrorCode::limit_exceeded};
            }
            return {LineStatus::ok, buf.substr(pos, i - pos), i + 2, ProtocolErrorCode::malformed_line};
        }
    }
    if (scan_limit - pos > max_line_bytes) {
        return {LineStatus::error, {}, pos, ProtocolErrorCode::limit_exceeded};
    }
    if (scan_limit >= max_head_bytes) {
        return {LineStatus::error, {}, pos, ProtocolErrorCode::limit_exceeded};
    }
    return {LineStatus::need_more, {}, pos, ProtocolErrorCode::malformed_line};
}

inline ProtocolErrorCode map_header_error(HeaderError err) noexcept {
    switch (err) {
        case HeaderError::invalid_name:
        case HeaderError::invalid_value:
            return ProtocolErrorCode::malformed_header;
        case HeaderError::too_many_fields:
        case HeaderError::too_many_bytes:
            return ProtocolErrorCode::limit_exceeded;
    }
    return ProtocolErrorCode::malformed_header;
}

inline Result<bool, ProtocolError> parse_header_block(std::string_view buf, std::size_t& pos,
    const HeadOptions& options, Headers& headers) {
    for (;;) {
        const LineResult lr = read_crlf_line(buf, pos, options.max_head_bytes, options.max_field_bytes);
        if (lr.status == LineStatus::need_more) {
            return false;
        }
        if (lr.status == LineStatus::error) {
            return std::unexpected(ProtocolError{lr.error});
        }
        pos = lr.next_pos;
        if (lr.line.empty()) {
            return true;
        }
        if (is_ows(static_cast<unsigned char>(lr.line.front()))) {
            return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_header});
        }
        const std::size_t colon = lr.line.find(':');
        if (colon == std::string_view::npos || colon == 0) {
            return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_header});
        }
        const std::string_view name = lr.line.substr(0, colon);
        if (!is_token(name)) {
            return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_header});
        }
        const std::string_view value = trim_ows(lr.line.substr(colon + 1));
        if (!is_valid_field_value(value)) {
            return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_header});
        }
        if (headers.size() >= options.max_fields) {
            return std::unexpected(ProtocolError{ProtocolErrorCode::limit_exceeded});
        }
        if (auto res = headers.append(name, value); !res) {
            return std::unexpected(ProtocolError{map_header_error(res.error())});
        }
    }
}

inline Result<std::uint64_t, ProtocolErrorCode> parse_content_length_value(
    std::string_view value) noexcept {
    if (value.empty()) {
        return std::unexpected(ProtocolErrorCode::invalid_content_length);
    }
    for (char ch : value) {
        if (!is_digit(static_cast<unsigned char>(ch))) {
            return std::unexpected(ProtocolErrorCode::invalid_content_length);
        }
    }
    std::uint64_t parsed = 0;
    const char* const begin = value.data();
    const char* const end = begin + value.size();
    const auto [ptr, ec] = std::from_chars(begin, end, parsed, 10);
    if (ec != std::errc{} || ptr != end) {
        return std::unexpected(ProtocolErrorCode::invalid_content_length);
    }
    return parsed;
}

struct FramingAnalysis {
    bool has_content_length = false;
    std::uint64_t content_length = 0;
    bool has_transfer_encoding = false;
};

inline Result<FramingAnalysis, ProtocolErrorCode> analyze_framing(
    const Headers& headers, std::string_view version) noexcept {
    FramingAnalysis out;
    bool saw_chunked = false;

    if (!headers.first("content-length") && !headers.first("transfer-encoding")) {
        return out;
    }

    for (const Header& h : headers.entries()) {
        if (ascii_iequals(h.name, "content-length")) {
            const std::string_view trimmed = trim_ows(h.value);
            auto cl_res = parse_content_length_value(trimmed);
            if (!cl_res) {
                return std::unexpected(cl_res.error());
            }
            if (out.has_content_length && out.content_length != *cl_res) {
                return std::unexpected(ProtocolErrorCode::conflicting_content_length);
            }
            out.has_content_length = true;
            out.content_length = *cl_res;
        } else if (ascii_iequals(h.name, "transfer-encoding")) {
            out.has_transfer_encoding = true;
            std::string_view rest = trim_ows(h.value);
            if (rest.empty()) {
                return std::unexpected(ProtocolErrorCode::invalid_framing);
            }
            for (;;) {
                const std::size_t comma = rest.find(',');
                const std::string_view item = trim_ows(
                    comma == std::string_view::npos ? rest : rest.substr(0, comma));
                if (item.empty()) {
                    return std::unexpected(ProtocolErrorCode::invalid_framing);
                }
                if (!is_token(item)) {
                    return std::unexpected(ProtocolErrorCode::unsupported_transfer_encoding);
                }
                if (ascii_iequals(item, "chunked")) {
                    if (saw_chunked) {
                        return std::unexpected(ProtocolErrorCode::invalid_framing);
                    }
                    saw_chunked = true;
                } else {
                    return std::unexpected(ProtocolErrorCode::unsupported_transfer_encoding);
                }
                if (comma == std::string_view::npos) {
                    break;
                }
                rest = rest.substr(comma + 1);
            }
        }
    }

    if (out.has_transfer_encoding && out.has_content_length) {
        return std::unexpected(ProtocolErrorCode::ambiguous_framing);
    }
    if (out.has_transfer_encoding && version == "HTTP/1.0") {
        return std::unexpected(ProtocolErrorCode::invalid_framing);
    }
    return out;
}

inline Result<BodyPlan, ProtocolErrorCode> resolve_request_body_plan(
    std::string_view method, std::string_view version, const Headers& headers) noexcept {
    auto framing_res = analyze_framing(headers, version);
    if (!framing_res) {
        return std::unexpected(framing_res.error());
    }
    const FramingAnalysis& f = *framing_res;
    if (method == "TRACE" || method == "CONNECT") {
        if (f.has_transfer_encoding || (f.has_content_length && f.content_length > 0)) {
            return std::unexpected(ProtocolErrorCode::invalid_framing);
        }
    }
    if (f.has_transfer_encoding) {
        return BodyPlan{Framing::chunked, 0};
    }
    if (f.has_content_length) {
        return BodyPlan{Framing::content_length, f.content_length};
    }
    return BodyPlan{Framing::none, 0};
}

inline Result<BodyPlan, ProtocolErrorCode> resolve_response_body_plan(
    unsigned status, std::string_view version, const Headers& headers) noexcept {
    auto framing_res = analyze_framing(headers, version);
    if (!framing_res) {
        return std::unexpected(framing_res.error());
    }
    const FramingAnalysis& f = *framing_res;
    if ((status >= 100u && status <= 199u) || status == 204u) {
        if (f.has_transfer_encoding || f.has_content_length) {
            return std::unexpected(ProtocolErrorCode::invalid_framing);
        }
        return BodyPlan{Framing::none, 0};
    }
    if (status == 304u) {
        return BodyPlan{Framing::none, 0};
    }
    if (f.has_transfer_encoding) {
        return BodyPlan{Framing::chunked, 0};
    }
    if (f.has_content_length) {
        return BodyPlan{Framing::content_length, f.content_length};
    }
    return BodyPlan{Framing::close_delimited, 0};
}

inline Result<void, SerializeError> validate_and_append_headers(
    std::string& out, const Headers& headers) {
    for (const Header& h : headers.entries()) {
        if (!is_token(h.name)) {
            return std::unexpected(SerializeError{ProtocolErrorCode::malformed_header});
        }
        const std::string_view value = trim_ows(h.value);
        if (!is_valid_field_value(value)) {
            return std::unexpected(SerializeError{ProtocolErrorCode::malformed_header});
        }
        out.append(h.name);
        out.append(": ");
        out.append(value);
        out.append("\r\n");
    }
    out.append("\r\n");
    return {};
}

inline std::size_t estimate_headers_bytes(const Headers& headers) noexcept {
    std::size_t total = 2;
    for (const Header& h : headers.entries()) {
        total += h.name.size() + 4 + h.value.size();
    }
    return total;
}

} // namespace detail

Result<std::optional<RequestHead>, ProtocolError> parse_request_head(
    Bytes data, HeadOptions options) {
    const std::string_view buf = detail::as_string_view(data);
    std::size_t pos = 0;

    const detail::LineResult start = detail::read_crlf_line(
        buf, pos, options.max_head_bytes, options.max_line_bytes);
    if (start.status == detail::LineStatus::need_more) {
        return std::optional<RequestHead>{};
    }
    if (start.status == detail::LineStatus::error) {
        return std::unexpected(ProtocolError{start.error});
    }
    pos = start.next_pos;

    if (start.line.empty()) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_line});
    }
    const std::size_t sp1 = start.line.find(' ');
    if (sp1 == std::string_view::npos) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_line});
    }
    const std::size_t sp2 = start.line.find(' ', sp1 + 1);
    if (sp2 == std::string_view::npos) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_line});
    }
    if (start.line.find(' ', sp2 + 1) != std::string_view::npos) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_line});
    }

    const std::string_view method = start.line.substr(0, sp1);
    const std::string_view target = start.line.substr(sp1 + 1, sp2 - (sp1 + 1));
    const std::string_view version = start.line.substr(sp2 + 1);

    if (!detail::is_token(method)) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_method});
    }
    if (!detail::is_valid_request_target(method, target)) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_target});
    }
    if (!detail::is_valid_http_version(version)) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_version});
    }

    Headers headers(HeaderOptions{options.max_fields, options.max_head_bytes});
    auto hdr_res = detail::parse_header_block(buf, pos, options, headers);
    if (!hdr_res) {
        return std::unexpected(hdr_res.error());
    }
    if (!*hdr_res) {
        return std::optional<RequestHead>{};
    }

    auto body_res = detail::resolve_request_body_plan(method, version, headers);
    if (!body_res) {
        return std::unexpected(ProtocolError{body_res.error()});
    }

    RequestHead head;
    head.method.assign(method);
    head.target.assign(target);
    head.version.assign(version);
    head.headers = std::move(headers);
    head.consumed = pos;
    head.body = *body_res;
    return std::optional<RequestHead>{std::move(head)};
}

Result<std::optional<ResponseHead>, ProtocolError> parse_response_head(
    Bytes data, HeadOptions options) {
    const std::string_view buf = detail::as_string_view(data);
    std::size_t pos = 0;

    const detail::LineResult start = detail::read_crlf_line(
        buf, pos, options.max_head_bytes, options.max_line_bytes);
    if (start.status == detail::LineStatus::need_more) {
        return std::optional<ResponseHead>{};
    }
    if (start.status == detail::LineStatus::error) {
        return std::unexpected(ProtocolError{start.error});
    }
    pos = start.next_pos;

    if (start.line.empty()) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_line});
    }
    const std::size_t sp1 = start.line.find(' ');
    if (sp1 == std::string_view::npos) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_line});
    }
    const std::string_view version = start.line.substr(0, sp1);
    if (!detail::is_valid_http_version(version)) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_version});
    }

    const std::size_t sp2 = start.line.find(' ', sp1 + 1);
    const std::string_view status_sv = (sp2 == std::string_view::npos)
        ? start.line.substr(sp1 + 1)
        : start.line.substr(sp1 + 1, sp2 - (sp1 + 1));
    const std::string_view reason = (sp2 == std::string_view::npos)
        ? std::string_view{}
        : start.line.substr(sp2 + 1);

    if (status_sv.size() != 3) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_status});
    }
    unsigned status = 0;
    for (char ch : status_sv) {
        const auto uc = static_cast<unsigned char>(ch);
        if (!detail::is_digit(uc)) {
            return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_status});
        }
        status = status * 10u + static_cast<unsigned>(uc - '0');
    }
    if (status < 100u || status > 599u) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_status});
    }
    if (!detail::is_valid_reason_phrase(reason)) {
        return std::unexpected(ProtocolError{ProtocolErrorCode::malformed_line});
    }

    Headers headers(HeaderOptions{options.max_fields, options.max_head_bytes});
    auto hdr_res = detail::parse_header_block(buf, pos, options, headers);
    if (!hdr_res) {
        return std::unexpected(hdr_res.error());
    }
    if (!*hdr_res) {
        return std::optional<ResponseHead>{};
    }

    auto body_res = detail::resolve_response_body_plan(status, version, headers);
    if (!body_res) {
        return std::unexpected(ProtocolError{body_res.error()});
    }

    ResponseHead head;
    head.status = status;
    head.reason.assign(reason);
    head.version.assign(version);
    head.headers = std::move(headers);
    head.consumed = pos;
    head.body = *body_res;
    return std::optional<ResponseHead>{std::move(head)};
}

Result<std::string, SerializeError> serialize_request_head(std::string_view method,
    std::string_view target, std::string_view version, const Headers& headers) {
    if (!detail::is_token(method)) {
        return std::unexpected(SerializeError{ProtocolErrorCode::malformed_method});
    }
    if (!detail::is_valid_request_target(method, target)) {
        return std::unexpected(SerializeError{ProtocolErrorCode::malformed_target});
    }
    if (!detail::is_valid_http_version(version)) {
        return std::unexpected(SerializeError{ProtocolErrorCode::malformed_version});
    }

    std::string out;
    out.reserve(method.size() + 1 + target.size() + 1 + version.size() + 2 +
        detail::estimate_headers_bytes(headers));
    out.append(method);
    out.push_back(' ');
    out.append(target);
    out.push_back(' ');
    out.append(version);
    out.append("\r\n");

    if (auto hdr_res = detail::validate_and_append_headers(out, headers); !hdr_res) {
        return std::unexpected(hdr_res.error());
    }
    if (auto body_res = detail::resolve_request_body_plan(method, version, headers); !body_res) {
        return std::unexpected(SerializeError{body_res.error()});
    }
    return out;
}

Result<std::string, SerializeError> serialize_response_head(unsigned status,
    std::string_view reason, std::string_view version, const Headers& headers) {
    if (status < 100u || status > 599u) {
        return std::unexpected(SerializeError{ProtocolErrorCode::malformed_status});
    }
    if (!detail::is_valid_reason_phrase(reason)) {
        return std::unexpected(SerializeError{ProtocolErrorCode::malformed_line});
    }
    if (!detail::is_valid_http_version(version)) {
        return std::unexpected(SerializeError{ProtocolErrorCode::malformed_version});
    }

    const char status_buf[3] = {
        static_cast<char>('0' + (status / 100u)),
        static_cast<char>('0' + ((status / 10u) % 10u)),
        static_cast<char>('0' + (status % 10u)),
    };

    std::string out;
    out.reserve(version.size() + 1 + 3 + 1 + reason.size() + 2 +
        detail::estimate_headers_bytes(headers));
    out.append(version);
    out.push_back(' ');
    out.append(status_buf, 3);
    out.push_back(' ');
    out.append(reason);
    out.append("\r\n");

    if (auto hdr_res = detail::validate_and_append_headers(out, headers); !hdr_res) {
        return std::unexpected(hdr_res.error());
    }
    if (auto body_res = detail::resolve_response_body_plan(status, version, headers); !body_res) {
        return std::unexpected(SerializeError{body_res.error()});
    }
    return out;
}

} // namespace cx::http
