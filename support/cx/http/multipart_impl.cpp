// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/http/multipart.hpp"
#endif

#include <cstddef>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::http {
namespace {

constexpr std::size_t kMaxBoundaryLength = 70;

constexpr bool is_ows(char c) noexcept {
    return c == ' ' || c == '\t';
}

constexpr bool is_bchar(unsigned char c) noexcept {
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
        return true;
    }
    switch (c) {
        case '\'':
        case '(':
        case ')':
        case '+':
        case '_':
        case ',':
        case '-':
        case '.':
        case '/':
        case ':':
        case '=':
        case '?':
        case ' ':
            return true;
        default:
            return false;
    }
}

constexpr bool is_tchar(unsigned char c) noexcept {
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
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

constexpr bool is_field_vchar_or_obs(unsigned char c) noexcept {
    return c == '\t' || c == ' ' || (c >= 0x21 && c <= 0x7E) || c >= 0x80;
}

bool is_valid_token(std::string_view sv) noexcept {
    if (sv.empty()) {
        return false;
    }
    for (char c : sv) {
        if (!is_tchar(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    return true;
}

bool is_valid_header_value(std::string_view sv) noexcept {
    for (char c : sv) {
        if (!is_field_vchar_or_obs(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    return true;
}

constexpr char ascii_tolower(char c) noexcept {
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c - 'A' + 'a');
    }
    return c;
}

std::string to_ascii_lower(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        out.push_back(ascii_tolower(c));
    }
    return out;
}

bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_tolower(a[i]) != ascii_tolower(b[i])) {
            return false;
        }
    }
    return true;
}

std::string_view trim_ows(std::string_view sv) noexcept {
    while (!sv.empty() && is_ows(sv.front())) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && is_ows(sv.back())) {
        sv.remove_suffix(1);
    }
    return sv;
}

std::size_t skip_ows(std::string_view sv, std::size_t pos) noexcept {
    while (pos < sv.size() && is_ows(sv[pos])) {
        ++pos;
    }
    return pos;
}

std::optional<std::size_t> checked_add(std::size_t a, std::size_t b) noexcept {
    if (a > (std::numeric_limits<std::size_t>::max)() - b) {
        return std::nullopt;
    }
    return a + b;
}

std::string_view bytes_to_sv(std::span<const std::byte> bytes) noexcept {
    if (bytes.empty()) {
        return {};
    }
    return std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

std::vector<std::byte> sv_to_bytes(std::string_view sv) {
    std::vector<std::byte> out;
    if (!sv.empty()) {
        const auto* raw = reinterpret_cast<const std::byte*>(sv.data());
        out.assign(raw, raw + sv.size());
    }
    return out;
}

void append_sv(std::vector<std::byte>& out, std::string_view sv) {
    if (sv.empty()) {
        return;
    }
    const auto* raw = reinterpret_cast<const std::byte*>(sv.data());
    out.insert(out.end(), raw, raw + sv.size());
}

void append_bytes(std::vector<std::byte>& out, std::span<const std::byte> bytes) {
    if (bytes.empty()) {
        return;
    }
    out.insert(out.end(), bytes.begin(), bytes.end());
}

MultipartError map_header_error(HeaderError err) noexcept {
    switch (err) {
        case HeaderError::invalid_name:
            return MultipartError::invalid_header_name;
        case HeaderError::invalid_value:
            return MultipartError::invalid_header_value;
        case HeaderError::too_many_fields:
            return MultipartError::too_many_part_headers;
        case HeaderError::too_many_bytes:
            return MultipartError::part_header_too_large;
    }
    return MultipartError::invalid_header_syntax;
}

struct QuotedParseResult {
    std::string value;
    std::size_t consumed;
};

std::optional<QuotedParseResult> parse_quoted_string(std::string_view sv) {
    if (sv.empty() || sv.front() != '"') {
        return std::nullopt;
    }
    std::string value;
    std::size_t i = 1;
    while (i < sv.size()) {
        char c = sv[i];
        if (c == '"') {
            return QuotedParseResult{std::move(value), i + 1};
        }
        if (c == '\\') {
            ++i;
            if (i >= sv.size()) {
                return std::nullopt;
            }
            if (!is_field_vchar_or_obs(static_cast<unsigned char>(sv[i]))) {
                return std::nullopt;
            }
            value.push_back(sv[i]);
            ++i;
            continue;
        }
        if (!is_field_vchar_or_obs(static_cast<unsigned char>(c))) {
            return std::nullopt;
        }
        value.push_back(c);
        ++i;
    }
    return std::nullopt;
}

bool append_quoted_string(std::string& out, std::string_view sv) {
    if (!is_valid_header_value(sv)) {
        return false;
    }
    out.push_back('"');
    for (char c : sv) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    out.push_back('"');
    return true;
}

enum class DelimiterKind {
    none,
    next_part,
    close,
};

struct DelimiterMatch {
    DelimiterKind kind = DelimiterKind::none;
    std::size_t next_pos = 0;
};

DelimiterMatch classify_delimiter_tail(std::string_view sv, std::size_t after_boundary) noexcept {
    if (after_boundary + 2 <= sv.size() && sv[after_boundary] == '-' && sv[after_boundary + 1] == '-') {
        std::size_t p = skip_ows(sv, after_boundary + 2);
        if (p == sv.size()) {
            return {DelimiterKind::close, p};
        }
        if (sv.substr(p).starts_with("\r\n")) {
            return {DelimiterKind::close, p + 2};
        }
        return {};
    }

    std::size_t p = skip_ows(sv, after_boundary);
    if (sv.substr(p).starts_with("\r\n")) {
        return {DelimiterKind::next_part, p + 2};
    }
    return {};
}

bool matches_delimiter_suffix_or_eof_crlf(std::string_view sv, std::size_t after_boundary) noexcept {
    std::size_t p = after_boundary;
    if (p + 2 <= sv.size() && sv[p] == '-' && sv[p + 1] == '-') {
        p += 2;
    }
    p = skip_ows(sv, p);
    if (p == sv.size()) {
        return true;
    }
    return sv.substr(p).starts_with("\r\n");
}

bool has_delimiter_collision(
    std::span<const std::byte> body,
    std::string_view dash_boundary,
    std::string_view crlf_dash_boundary) noexcept {
    const std::string_view sv = bytes_to_sv(body);
    if (sv.starts_with(dash_boundary) && matches_delimiter_suffix_or_eof_crlf(sv, dash_boundary.size())) {
        return true;
    }
    std::size_t search_pos = 0;
    while (true) {
        const std::size_t idx = sv.find(crlf_dash_boundary, search_pos);
        if (idx == std::string_view::npos) {
            return false;
        }
        if (matches_delimiter_suffix_or_eof_crlf(sv, idx + crlf_dash_boundary.size())) {
            return true;
        }
        search_pos = idx + 2;
    }
}

Result<void, MultipartError> verify_part_content_disposition(const Part& part) {
    auto cd = part_content_disposition(part);
    if (!cd) {
        return std::unexpected(cd.error());
    }
    if (!cd->has_value()) {
        return std::unexpected(MultipartError::invalid_content_disposition);
    }
    const MultipartContentDisposition& val = **cd;
    if (val.type != "form-data" || !val.name.has_value() || val.name->empty()) {
        return std::unexpected(MultipartError::invalid_content_disposition);
    }
    return {};
}

} // namespace

bool is_valid_boundary(std::string_view boundary) noexcept {
    if (boundary.empty() || boundary.size() > kMaxBoundaryLength) {
        return false;
    }
    for (char c : boundary) {
        if (!is_bchar(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    return boundary.back() != ' ';
}

Result<void, MultipartError> validate_boundary(std::string_view boundary) noexcept {
    if (!is_valid_boundary(boundary)) {
        return std::unexpected(MultipartError::invalid_boundary);
    }
    return {};
}

Result<std::string, MultipartError> extract_boundary(std::string_view content_type) {
    const std::string_view sv = trim_ows(content_type);
    if (sv.empty()) {
        return std::unexpected(MultipartError::invalid_content_type);
    }

    const std::size_t semi = sv.find(';');
    const std::string_view media_type = trim_ows(semi == std::string_view::npos ? sv : sv.substr(0, semi));
    if (!ascii_iequals(media_type, "multipart/form-data")) {
        return std::unexpected(MultipartError::invalid_content_type);
    }
    if (semi == std::string_view::npos) {
        return std::unexpected(MultipartError::invalid_content_type);
    }

    bool found_boundary = false;
    std::string boundary;
    std::size_t pos = semi + 1;

    while (pos < sv.size()) {
        pos = skip_ows(sv, pos);
        if (pos >= sv.size()) {
            break;
        }
        if (sv[pos] == ';') {
            ++pos;
            continue;
        }

        const std::size_t eq = sv.find('=', pos);
        const std::size_t next_semi = sv.find(';', pos);
        if (eq == std::string_view::npos || (next_semi != std::string_view::npos && next_semi < eq)) {
            return std::unexpected(MultipartError::invalid_content_type);
        }

        const std::string_view pname = trim_ows(sv.substr(pos, eq - pos));
        if (!is_valid_token(pname)) {
            return std::unexpected(MultipartError::invalid_content_type);
        }

        pos = skip_ows(sv, eq + 1);
        std::string pval;
        if (pos < sv.size() && sv[pos] == '"') {
            auto qres = parse_quoted_string(sv.substr(pos));
            if (!qres) {
                return std::unexpected(MultipartError::invalid_content_type);
            }
            pval = std::move(qres->value);
            pos = skip_ows(sv, pos + qres->consumed);
            if (pos < sv.size() && sv[pos] != ';') {
                return std::unexpected(MultipartError::invalid_content_type);
            }
        } else {
            const std::size_t semi_end = sv.find(';', pos);
            const std::string_view raw_val =
                semi_end == std::string_view::npos ? sv.substr(pos) : sv.substr(pos, semi_end - pos);
            const std::string_view token_val = trim_ows(raw_val);
            if (!is_valid_token(token_val)) {
                return std::unexpected(MultipartError::invalid_content_type);
            }
            pval.assign(token_val);
            pos = semi_end == std::string_view::npos ? sv.size() : semi_end;
        }

        if (ascii_iequals(pname, "boundary")) {
            if (found_boundary) {
                return std::unexpected(MultipartError::invalid_content_type);
            }
            found_boundary = true;
            boundary = std::move(pval);
        }

        if (pos < sv.size() && sv[pos] == ';') {
            ++pos;
        }
    }

    if (!found_boundary) {
        return std::unexpected(MultipartError::invalid_content_type);
    }
    if (auto valid = validate_boundary(boundary); !valid) {
        return std::unexpected(valid.error());
    }
    return boundary;
}

Result<std::string, MultipartError> format_content_type(std::string_view boundary) {
    if (auto valid = validate_boundary(boundary); !valid) {
        return std::unexpected(valid.error());
    }
    std::string out = "multipart/form-data; boundary=";
    if (is_valid_token(boundary)) {
        out.append(boundary);
    } else {
        out.push_back('"');
        out.append(boundary);
        out.push_back('"');
    }
    return out;
}

Result<MultipartContentDisposition, MultipartError> parse_multipart_content_disposition(std::string_view value) {
    const std::string_view sv = trim_ows(value);
    if (sv.empty()) {
        return std::unexpected(MultipartError::invalid_content_disposition);
    }

    const std::size_t semi = sv.find(';');
    const std::string_view raw_type = trim_ows(semi == std::string_view::npos ? sv : sv.substr(0, semi));
    if (!is_valid_token(raw_type)) {
        return std::unexpected(MultipartError::invalid_content_disposition);
    }

    MultipartContentDisposition result;
    result.type = to_ascii_lower(raw_type);
    if (semi == std::string_view::npos) {
        return result;
    }

    std::size_t pos = semi + 1;
    while (pos < sv.size()) {
        pos = skip_ows(sv, pos);
        if (pos >= sv.size()) {
            break;
        }
        if (sv[pos] == ';') {
            ++pos;
            continue;
        }

        const std::size_t eq = sv.find('=', pos);
        const std::size_t next_semi = sv.find(';', pos);
        if (eq == std::string_view::npos || (next_semi != std::string_view::npos && next_semi < eq)) {
            return std::unexpected(MultipartError::invalid_content_disposition);
        }

        const std::string_view raw_pname = trim_ows(sv.substr(pos, eq - pos));
        if (!is_valid_token(raw_pname)) {
            return std::unexpected(MultipartError::invalid_content_disposition);
        }
        std::string pname = to_ascii_lower(raw_pname);
        for (const auto& existing : result.parameters) {
            if (existing.name == pname) {
                return std::unexpected(MultipartError::invalid_content_disposition);
            }
        }

        pos = skip_ows(sv, eq + 1);
        std::string pval;
        if (pos < sv.size() && sv[pos] == '"') {
            auto qres = parse_quoted_string(sv.substr(pos));
            if (!qres) {
                return std::unexpected(MultipartError::invalid_content_disposition);
            }
            pval = std::move(qres->value);
            pos = skip_ows(sv, pos + qres->consumed);
            if (pos < sv.size() && sv[pos] != ';') {
                return std::unexpected(MultipartError::invalid_content_disposition);
            }
        } else {
            const std::size_t semi_end = sv.find(';', pos);
            const std::string_view raw_val =
                semi_end == std::string_view::npos ? sv.substr(pos) : sv.substr(pos, semi_end - pos);
            const std::string_view token_val = trim_ows(raw_val);
            if (!is_valid_token(token_val)) {
                return std::unexpected(MultipartError::invalid_content_disposition);
            }
            pval.assign(token_val);
            pos = semi_end == std::string_view::npos ? sv.size() : semi_end;
        }

        if (pname == "name") {
            result.name = pval;
        } else if (pname == "filename") {
            result.filename = pval;
        }
        result.parameters.push_back(ContentDispositionParameter{std::move(pname), std::move(pval)});

        if (pos < sv.size() && sv[pos] == ';') {
            ++pos;
        }
    }

    return result;
}

Result<std::optional<MultipartContentDisposition>, MultipartError> part_content_disposition(const Part& part) {
    std::optional<std::string_view> raw;
    for (const auto& h : part.headers.entries()) {
        if (ascii_iequals(h.name, "content-disposition")) {
            if (raw.has_value()) {
                return std::unexpected(MultipartError::invalid_content_disposition);
            }
            raw = h.value;
        }
    }
    if (!raw.has_value()) {
        return std::optional<MultipartContentDisposition>{std::nullopt};
    }
    auto parsed = parse_multipart_content_disposition(*raw);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    return std::optional<MultipartContentDisposition>{std::move(*parsed)};
}

Result<std::string, MultipartError> format_multipart_content_disposition(const MultipartContentDisposition& disposition) {
    if (!is_valid_token(disposition.type)) {
        return std::unexpected(MultipartError::invalid_content_disposition);
    }

    std::string out = to_ascii_lower(disposition.type);
    std::vector<std::string> emitted;

    if (disposition.name.has_value()) {
        out.append("; name=");
        if (!append_quoted_string(out, *disposition.name)) {
            return std::unexpected(MultipartError::invalid_content_disposition);
        }
        emitted.emplace_back("name");
    }
    if (disposition.filename.has_value()) {
        out.append("; filename=");
        if (!append_quoted_string(out, *disposition.filename)) {
            return std::unexpected(MultipartError::invalid_content_disposition);
        }
        emitted.emplace_back("filename");
    }

    for (const auto& param : disposition.parameters) {
        if (!is_valid_token(param.name) || !is_valid_header_value(param.value)) {
            return std::unexpected(MultipartError::invalid_content_disposition);
        }
        std::string pname = to_ascii_lower(param.name);

        bool duplicate = false;
        for (const auto& e : emitted) {
            if (e == pname) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            if (pname == "name" && disposition.name.has_value() && *disposition.name == param.value) {
                continue;
            }
            if (pname == "filename" && disposition.filename.has_value() && *disposition.filename == param.value) {
                continue;
            }
            return std::unexpected(MultipartError::invalid_content_disposition);
        }
        emitted.push_back(pname);

        out.append("; ");
        out.append(pname);
        out.push_back('=');
        if (!pname.empty() && pname.back() == '*' && is_valid_token(param.value)) {
            out.append(param.value);
        } else if (!append_quoted_string(out, param.value)) {
            return std::unexpected(MultipartError::invalid_content_disposition);
        }
    }

    return out;
}

Result<void, MultipartError> set_content_disposition(Part& part, const MultipartContentDisposition& disposition) {
    auto formatted = format_multipart_content_disposition(disposition);
    if (!formatted) {
        return std::unexpected(formatted.error());
    }
    auto res = part.headers.set("Content-Disposition", *formatted);
    if (!res) {
        return std::unexpected(map_header_error(res.error()));
    }
    return {};
}

Result<std::vector<Part>, MultipartError> parse_multipart(
    std::span<const std::byte> body,
    std::string_view boundary,
    MultipartOptions options) {
    if (auto valid = validate_boundary(boundary); !valid) {
        return std::unexpected(valid.error());
    }
    if (body.size() > options.max_total_bytes) {
        return std::unexpected(MultipartError::input_too_large);
    }

    const std::string_view sv = bytes_to_sv(body);
    std::string dash_boundary = "--";
    dash_boundary.append(boundary);
    std::string crlf_dash_boundary = "\r\n";
    crlf_dash_boundary.append(dash_boundary);

    std::size_t pos = 0;
    bool found_initial = false;
    bool initial_closed = false;

    if (sv.starts_with(dash_boundary)) {
        const DelimiterMatch m = classify_delimiter_tail(sv, dash_boundary.size());
        if (m.kind == DelimiterKind::close) {
            found_initial = true;
            initial_closed = true;
            pos = m.next_pos;
        } else if (m.kind == DelimiterKind::next_part) {
            found_initial = true;
            pos = m.next_pos;
        }
    }

    if (!found_initial) {
        std::size_t search_pos = 0;
        while (true) {
            const std::size_t idx = sv.find(crlf_dash_boundary, search_pos);
            if (idx == std::string_view::npos) {
                return std::unexpected(MultipartError::missing_initial_boundary);
            }
            const DelimiterMatch m = classify_delimiter_tail(sv, idx + crlf_dash_boundary.size());
            if (m.kind != DelimiterKind::none) {
                if (!options.allow_preamble) {
                    return std::unexpected(MultipartError::preamble_not_allowed);
                }
                found_initial = true;
                initial_closed = (m.kind == DelimiterKind::close);
                pos = m.next_pos;
                break;
            }
            search_pos = idx + 2;
        }
    }

    std::vector<Part> parts;
    if (initial_closed) {
        if (pos < sv.size() && !options.allow_epilogue) {
            return std::unexpected(MultipartError::epilogue_not_allowed);
        }
        return parts;
    }

    std::size_t total_header_bytes = 0;
    std::size_t total_body_bytes = 0;

    while (true) {
        if (parts.size() >= options.max_parts) {
            return std::unexpected(MultipartError::too_many_parts);
        }

        Part part{
            Headers(HeaderOptions{
                .max_fields = options.max_part_header_fields,
                .max_bytes = options.max_part_header_bytes,
            }),
            {},
        };

        std::size_t part_header_bytes = 0;
        while (true) {
            const std::size_t lf = sv.find('\n', pos);
            if (lf == std::string_view::npos) {
                if (sv.size() - pos > options.max_part_header_bytes - part_header_bytes) {
                    return std::unexpected(MultipartError::part_header_too_large);
                }
                return std::unexpected(MultipartError::unexpected_eof);
            }
            if (lf == pos || sv[lf - 1] != '\r') {
                return std::unexpected(MultipartError::invalid_line_ending);
            }
            const std::string_view line = sv.substr(pos, lf - 1 - pos);
            if (line.find('\r') != std::string_view::npos) {
                return std::unexpected(MultipartError::invalid_line_ending);
            }

            const std::size_t line_wire_bytes = (lf + 1) - pos;
            if (line_wire_bytes > options.max_part_header_bytes - part_header_bytes) {
                return std::unexpected(MultipartError::part_header_too_large);
            }
            part_header_bytes += line_wire_bytes;
            if (part_header_bytes > options.max_total_header_bytes - total_header_bytes) {
                return std::unexpected(MultipartError::total_headers_too_large);
            }

            pos = lf + 1;
            if (line.empty()) {
                break;
            }

            if (is_ows(line.front())) {
                return std::unexpected(MultipartError::invalid_header_syntax);
            }
            const std::size_t colon = line.find(':');
            if (colon == std::string_view::npos) {
                return std::unexpected(MultipartError::invalid_header_syntax);
            }

            const std::string_view hname = line.substr(0, colon);
            const std::string_view hval = trim_ows(line.substr(colon + 1));
            auto appended = part.headers.append(hname, hval);
            if (!appended) {
                return std::unexpected(map_header_error(appended.error()));
            }
        }
        total_header_bytes += part_header_bytes;

        if (options.require_content_disposition) {
            if (auto cd_ok = verify_part_content_disposition(part); !cd_ok) {
                return std::unexpected(cd_ok.error());
            }
        }

        std::size_t search_pos = pos;
        DelimiterMatch next_delim;
        std::size_t body_end = 0;
        while (true) {
            const std::size_t idx = sv.find(crlf_dash_boundary, search_pos);
            if (idx == std::string_view::npos) {
                return std::unexpected(MultipartError::missing_closing_boundary);
            }
            const DelimiterMatch m = classify_delimiter_tail(sv, idx + crlf_dash_boundary.size());
            if (m.kind != DelimiterKind::none) {
                body_end = idx;
                next_delim = m;
                break;
            }
            search_pos = idx + 2;
        }

        const std::string_view part_body = sv.substr(pos, body_end - pos);
        if (part_body.size() > options.max_part_body_bytes) {
            return std::unexpected(MultipartError::part_body_too_large);
        }
        if (part_body.size() > options.max_total_body_bytes - total_body_bytes) {
            return std::unexpected(MultipartError::total_body_too_large);
        }
        total_body_bytes += part_body.size();
        part.body = sv_to_bytes(part_body);
        parts.push_back(std::move(part));

        pos = next_delim.next_pos;
        if (next_delim.kind == DelimiterKind::close) {
            if (pos < sv.size() && !options.allow_epilogue) {
                return std::unexpected(MultipartError::epilogue_not_allowed);
            }
            break;
        }
    }

    return parts;
}

Result<std::vector<std::byte>, MultipartError> serialize_multipart(
    std::span<const Part> parts,
    std::string_view boundary,
    MultipartOptions options) {
    if (auto valid = validate_boundary(boundary); !valid) {
        return std::unexpected(valid.error());
    }
    if (parts.size() > options.max_parts) {
        return std::unexpected(MultipartError::too_many_parts);
    }

    std::string dash_boundary = "--";
    dash_boundary.append(boundary);
    std::string crlf_dash_boundary = "\r\n";
    crlf_dash_boundary.append(dash_boundary);

    std::size_t total_header_bytes = 0;
    std::size_t total_body_bytes = 0;
    std::size_t total_output_bytes = 0;

    for (const Part& part : parts) {
        if (part.headers.size() > options.max_part_header_fields) {
            return std::unexpected(MultipartError::too_many_part_headers);
        }
        if (options.require_content_disposition) {
            if (auto cd_ok = verify_part_content_disposition(part); !cd_ok) {
                return std::unexpected(cd_ok.error());
            }
        }

        std::size_t part_header_bytes = 2;
        for (const Header& h : part.headers.entries()) {
            if (!is_valid_token(h.name)) {
                return std::unexpected(MultipartError::invalid_header_name);
            }
            if (!is_valid_header_value(h.value)) {
                return std::unexpected(MultipartError::invalid_header_value);
            }
            const auto line_len = checked_add(h.name.size() + 2, h.value.size() + 2);
            if (!line_len) {
                return std::unexpected(MultipartError::part_header_too_large);
            }
            const auto next_part_hdr = checked_add(part_header_bytes, *line_len);
            if (!next_part_hdr || *next_part_hdr > options.max_part_header_bytes) {
                return std::unexpected(MultipartError::part_header_too_large);
            }
            part_header_bytes = *next_part_hdr;
        }

        const auto next_total_hdr = checked_add(total_header_bytes, part_header_bytes);
        if (!next_total_hdr || *next_total_hdr > options.max_total_header_bytes) {
            return std::unexpected(MultipartError::total_headers_too_large);
        }
        total_header_bytes = *next_total_hdr;

        if (part.body.size() > options.max_part_body_bytes) {
            return std::unexpected(MultipartError::part_body_too_large);
        }
        const auto next_total_body = checked_add(total_body_bytes, part.body.size());
        if (!next_total_body || *next_total_body > options.max_total_body_bytes) {
            return std::unexpected(MultipartError::total_body_too_large);
        }
        total_body_bytes = *next_total_body;

        if (has_delimiter_collision(part.body, dash_boundary, crlf_dash_boundary)) {
            return std::unexpected(MultipartError::boundary_collision);
        }

        const auto part_prefix = checked_add(dash_boundary.size() + 2, part_header_bytes);
        const auto part_payload = checked_add(part.body.size(), 2);
        if (!part_prefix || !part_payload) {
            return std::unexpected(MultipartError::output_too_large);
        }
        const auto part_total = checked_add(*part_prefix, *part_payload);
        const auto next_out = part_total ? checked_add(total_output_bytes, *part_total) : std::nullopt;
        if (!next_out || *next_out > options.max_total_bytes) {
            return std::unexpected(MultipartError::output_too_large);
        }
        total_output_bytes = *next_out;
    }

    const auto final_out = checked_add(total_output_bytes, dash_boundary.size() + 4);
    if (!final_out || *final_out > options.max_total_bytes) {
        return std::unexpected(MultipartError::output_too_large);
    }

    std::vector<std::byte> out;
    out.reserve(*final_out);

    for (const Part& part : parts) {
        append_sv(out, dash_boundary);
        append_sv(out, "\r\n");
        for (const Header& h : part.headers.entries()) {
            append_sv(out, h.name);
            append_sv(out, ": ");
            append_sv(out, h.value);
            append_sv(out, "\r\n");
        }
        append_sv(out, "\r\n");
        append_bytes(out, part.body);
        append_sv(out, "\r\n");
    }

    append_sv(out, dash_boundary);
    append_sv(out, "--\r\n");
    return out;
}

} // namespace cx::http
