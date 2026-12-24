// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include <cstddef>
#include <expected>
#include <utility>
#endif

namespace cx::http {
namespace {

constexpr bool is_ascii_alpha(char ch) noexcept {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

constexpr bool is_ascii_digit(char ch) noexcept {
    return ch >= '0' && ch <= '9';
}

constexpr bool is_ascii_alnum(char ch) noexcept {
    return is_ascii_alpha(ch) || is_ascii_digit(ch);
}

constexpr bool is_hex_digit(char ch) noexcept {
    return is_ascii_digit(ch) || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
}

constexpr char to_ascii_lower(char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch + ('a' - 'A'));
    }
    return ch;
}

std::string to_ascii_lower_string(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char ch : sv) {
        out.push_back(to_ascii_lower(ch));
    }
    return out;
}

bool is_valid_scheme_syntax(std::string_view scheme) noexcept {
    if (scheme.empty() || !is_ascii_alpha(scheme.front())) {
        return false;
    }
    for (std::size_t i = 1; i < scheme.size(); ++i) {
        const char ch = scheme[i];
        if (!is_ascii_alnum(ch) && ch != '+' && ch != '-' && ch != '.') {
            return false;
        }
    }
    return true;
}

bool has_valid_percent_escapes(std::string_view sv) noexcept {
    for (std::size_t i = 0; i < sv.size(); ++i) {
        if (sv[i] == '%') {
            if (i + 2 >= sv.size() || !is_hex_digit(sv[i + 1]) || !is_hex_digit(sv[i + 2])) {
                return false;
            }
            i += 2;
        }
    }
    return true;
}

bool parse_ipv4(std::string_view sv) noexcept {
    if (sv.empty() || sv.size() > 15) {
        return false;
    }
    std::size_t octets = 0;
    std::size_t pos = 0;
    while (pos < sv.size()) {
        if (octets >= 4) {
            return false;
        }
        const std::size_t dot = sv.find('.', pos);
        const std::string_view part =
            (dot == std::string_view::npos) ? sv.substr(pos) : sv.substr(pos, dot - pos);
        if (part.empty() || part.size() > 3) {
            return false;
        }
        if (part.size() > 1 && part.front() == '0') {
            return false;
        }
        std::uint32_t value = 0;
        for (char ch : part) {
            if (!is_ascii_digit(ch)) {
                return false;
            }
            value = value * 10u + static_cast<std::uint32_t>(ch - '0');
        }
        if (value > 255u) {
            return false;
        }
        ++octets;
        if (dot == std::string_view::npos) {
            break;
        }
        pos = dot + 1;
        if (pos == sv.size()) {
            return false;
        }
    }
    return octets == 4;
}

bool is_valid_hex_group(std::string_view group) noexcept {
    if (group.empty() || group.size() > 4) {
        return false;
    }
    for (char ch : group) {
        if (!is_hex_digit(ch)) {
            return false;
        }
    }
    return true;
}

bool count_ipv6_side_groups(std::string_view side, bool allow_trailing_ipv4, std::size_t& out_groups) noexcept {
    out_groups = 0;
    if (side.empty()) {
        return true;
    }
    if (side.front() == ':' || side.back() == ':') {
        return false;
    }
    std::size_t pos = 0;
    while (pos < side.size()) {
        const std::size_t colon = side.find(':', pos);
        const bool is_last = (colon == std::string_view::npos);
        const std::string_view token = is_last ? side.substr(pos) : side.substr(pos, colon - pos);
        if (token.empty()) {
            return false;
        }
        if (token.find('.') != std::string_view::npos) {
            if (!allow_trailing_ipv4 || !is_last || !parse_ipv4(token)) {
                return false;
            }
            out_groups += 2;
        } else {
            if (!is_valid_hex_group(token)) {
                return false;
            }
            ++out_groups;
        }
        if (is_last) {
            break;
        }
        pos = colon + 1;
    }
    return true;
}

bool is_valid_ipv6(std::string_view body) noexcept {
    if (body.empty() || body.size() > 45) {
        return false;
    }
    for (char ch : body) {
        if (!is_hex_digit(ch) && ch != ':' && ch != '.') {
            return false;
        }
    }
    if (body.find(":::") != std::string_view::npos) {
        return false;
    }

    const std::size_t dbl = body.find("::");
    if (dbl == std::string_view::npos) {
        std::size_t groups = 0;
        return count_ipv6_side_groups(body, true, groups) && groups == 8;
    }

    if (body.find("::", dbl + 2) != std::string_view::npos) {
        return false;
    }

    const std::string_view left = body.substr(0, dbl);
    const std::string_view right = body.substr(dbl + 2);

    std::size_t left_groups = 0;
    std::size_t right_groups = 0;
    if (!count_ipv6_side_groups(left, false, left_groups)) {
        return false;
    }
    if (!count_ipv6_side_groups(right, true, right_groups)) {
        return false;
    }
    return (left_groups + right_groups) < 8;
}

bool is_valid_ascii_host(std::string_view host) noexcept {
    if (host.empty() || host.size() > 254) {
        return false;
    }
    bool had_trailing_dot = false;
    std::string_view effective = host;
    if (effective.back() == '.') {
        had_trailing_dot = true;
        effective.remove_suffix(1);
    }
    if (effective.empty() || effective.size() > 253 || effective.front() == '.' || effective.back() == '.') {
        return false;
    }

    std::string_view last_label;
    std::size_t pos = 0;
    while (pos < effective.size()) {
        const std::size_t dot = effective.find('.', pos);
        const std::string_view label =
            (dot == std::string_view::npos) ? effective.substr(pos) : effective.substr(pos, dot - pos);
        if (label.empty() || label.size() > 63) {
            return false;
        }
        if (!is_ascii_alnum(label.front()) || !is_ascii_alnum(label.back())) {
            return false;
        }
        for (char ch : label) {
            if (!is_ascii_alnum(ch) && ch != '-') {
                return false;
            }
        }
        last_label = label;
        if (dot == std::string_view::npos) {
            break;
        }
        pos = dot + 1;
    }

    bool last_all_digits = true;
    for (char ch : last_label) {
        if (!is_ascii_digit(ch)) {
            last_all_digits = false;
            break;
        }
    }
    if (last_all_digits) {
        return !had_trailing_dot && parse_ipv4(effective);
    }
    return true;
}

bool parse_port(std::string_view port_str, std::uint16_t& out) noexcept {
    if (port_str.empty()) {
        return false;
    }
    std::uint32_t value = 0;
    for (char ch : port_str) {
        if (!is_ascii_digit(ch)) {
            return false;
        }
        value = value * 10u + static_cast<std::uint32_t>(ch - '0');
        if (value > 65535u) {
            return false;
        }
    }
    if (value == 0u) {
        return false;
    }
    out = static_cast<std::uint16_t>(value);
    return true;
}

} // namespace

Result<Url, UrlError> Url::parse(TextView input) {
    const std::string_view raw = input.utf8();
    if (raw.empty()) {
        return std::unexpected(UrlError::invalid_input);
    }
    for (char ch : raw) {
        const auto uc = static_cast<unsigned char>(ch);
        if (uc <= 0x20u || uc == 0x7Fu || uc >= 0x80u || ch == '\\') {
            return std::unexpected(UrlError::invalid_input);
        }
    }

    const std::size_t scheme_delim = raw.find_first_of(":/?#");
    if (scheme_delim == std::string_view::npos || raw[scheme_delim] != ':') {
        return std::unexpected(UrlError::invalid_input);
    }
    const std::string_view raw_scheme = raw.substr(0, scheme_delim);
    if (!is_valid_scheme_syntax(raw_scheme)) {
        return std::unexpected(UrlError::invalid_input);
    }

    std::string scheme = to_ascii_lower_string(raw_scheme);
    bool secure = false;
    std::uint16_t port = 80;
    if (scheme == "http") {
        secure = false;
        port = 80;
    } else if (scheme == "https") {
        secure = true;
        port = 443;
    } else {
        return std::unexpected(UrlError::unsupported_scheme);
    }

    std::string_view rest = raw.substr(scheme_delim + 1);
    if (rest.size() < 2 || rest[0] != '/' || rest[1] != '/') {
        return std::unexpected(UrlError::invalid_authority);
    }
    rest.remove_prefix(2);

    const std::size_t auth_end = rest.find_first_of("/?#");
    const std::string_view authority =
        (auth_end == std::string_view::npos) ? rest : rest.substr(0, auth_end);
    const std::string_view remainder =
        (auth_end == std::string_view::npos) ? std::string_view{} : rest.substr(auth_end);

    if (authority.empty() || authority.find('@') != std::string_view::npos) {
        return std::unexpected(UrlError::invalid_authority);
    }

    std::string host;
    bool explicit_port = false;
    if (authority.front() == '[') {
        const std::size_t close_bracket = authority.find(']');
        if (close_bracket == std::string_view::npos) {
            return std::unexpected(UrlError::invalid_host);
        }
        const std::string_view ipv6_body = authority.substr(1, close_bracket - 1);
        if (!is_valid_ipv6(ipv6_body)) {
            return std::unexpected(UrlError::invalid_host);
        }
        host.reserve(ipv6_body.size() + 2);
        host.push_back('[');
        for (char ch : ipv6_body) {
            host.push_back(to_ascii_lower(ch));
        }
        host.push_back(']');

        const std::string_view after_bracket = authority.substr(close_bracket + 1);
        if (!after_bracket.empty()) {
            if (after_bracket.front() != ':') {
                return std::unexpected(UrlError::invalid_authority);
            }
            if (!parse_port(after_bracket.substr(1), port)) {
                return std::unexpected(UrlError::invalid_port);
            }
            explicit_port = true;
        }
    } else {
        if (authority.find_first_of("[]") != std::string_view::npos) {
            return std::unexpected(UrlError::invalid_host);
        }
        const std::size_t colon_pos = authority.find(':');
        std::string_view host_part = authority;
        if (colon_pos != std::string_view::npos) {
            host_part = authority.substr(0, colon_pos);
            const std::string_view port_part = authority.substr(colon_pos + 1);
            if (!is_valid_ascii_host(host_part)) {
                return std::unexpected(UrlError::invalid_host);
            }
            if (!parse_port(port_part, port)) {
                return std::unexpected(UrlError::invalid_port);
            }
            explicit_port = true;
        } else if (!is_valid_ascii_host(host_part)) {
            return std::unexpected(UrlError::invalid_host);
        }
        host = to_ascii_lower_string(host_part);
    }

    const std::size_t hash_pos = remainder.find('#');
    const std::string_view before_hash =
        (hash_pos == std::string_view::npos) ? remainder : remainder.substr(0, hash_pos);
    const std::string_view fragment_part =
        (hash_pos == std::string_view::npos) ? std::string_view{} : remainder.substr(hash_pos + 1);

    const std::size_t query_pos = before_hash.find('?');
    const std::string_view path_part =
        (query_pos == std::string_view::npos) ? before_hash : before_hash.substr(0, query_pos);
    const std::string_view query_part =
        (query_pos == std::string_view::npos) ? std::string_view{} : before_hash.substr(query_pos + 1);

    if (!has_valid_percent_escapes(path_part) ||
        !has_valid_percent_escapes(query_part) ||
        !has_valid_percent_escapes(fragment_part)) {
        return std::unexpected(UrlError::invalid_input);
    }

    Url result;
    result.scheme_ = std::move(scheme);
    result.host_ = std::move(host);
    result.path_ = path_part.empty() ? std::string("/") : std::string(path_part);
    result.query_ = std::string(query_part);
    result.fragment_ = std::string(fragment_part);
    result.port_ = port;
    result.explicit_port_ = explicit_port;
    result.secure_ = secure;
    return result;
}

std::string Url::request_target() const {
    std::string target = path_.empty() ? std::string("/") : path_;
    if (!query_.empty()) {
        target.push_back('?');
        target.append(query_);
    }
    return target;
}

} // namespace cx::http
