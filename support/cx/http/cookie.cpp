// SPDX-License-Identifier: Apache-2.0
#include "cx/http/cookie.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>

namespace cx::http {
namespace {

bool token_char(unsigned char c) noexcept {
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
        (c >= 'a' && c <= 'z')) return true;
    switch (c) {
    case '!': case '#': case '$': case '%': case '&': case '\'': case '*':
    case '+': case '-': case '.': case '^': case '_': case '`': case '|': case '~':
        return true;
    default: return false;
    }
}

bool valid_name(std::string_view s) noexcept {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return token_char(c); });
}

bool valid_value(std::string_view s) noexcept {
    // RFC cookie-octet: !, #..+, -..:, <..[, ]..~. Quotes, comma,
    // semicolon, backslash, whitespace, controls, and non-ASCII are excluded.
    return std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return c == 0x21 || (c >= 0x23 && c <= 0x2b) ||
               (c >= 0x2d && c <= 0x3a) || (c >= 0x3c && c <= 0x5b) ||
               (c >= 0x5d && c <= 0x7e);
    });
}

bool valid_attribute(std::string_view s) noexcept {
    if (s.empty()) return false;
    for (unsigned char c : s) if (c < 0x20 || c == 0x7f || c == ';' || c == '\r' || c == '\n') return false;
    return true;
}

bool equal_name(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        unsigned char x = static_cast<unsigned char>(a[i]);
        unsigned char y = static_cast<unsigned char>(b[i]);
        if (x >= 'A' && x <= 'Z') x = static_cast<unsigned char>(x + ('a' - 'A'));
        if (y >= 'A' && y <= 'Z') y = static_cast<unsigned char>(y + ('a' - 'A'));
        if (x != y) return false;
    }
    return true;
}

} // namespace

Result<void, CookieError> Cookies::parse(std::string_view input) {
    // Parse into a temporary collection so a malformed/oversized header leaves
    // the existing collection unchanged. Repeated parse calls append entries.
    auto next = cookies_;
    std::size_t next_bytes = bytes_;
    std::size_t pos = 0;
    while (pos < input.size()) {
        while (pos < input.size() && (input[pos] == ' ' || input[pos] == '\t' || input[pos] == ';')) ++pos;
        if (pos == input.size()) break;
        const auto end = input.find(';', pos);
        const auto stop = end == std::string_view::npos ? input.size() : end;
        auto pair = input.substr(pos, stop - pos);
        auto eq = pair.find('=');
        if (eq == std::string_view::npos) return std::unexpected(CookieError::invalid_value);
        auto name = pair.substr(0, eq);
        auto value = pair.substr(eq + 1);
        while (!name.empty() && (name.back() == ' ' || name.back() == '\t')) name.remove_suffix(1);
        while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
        while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
        if (!valid_name(name)) return std::unexpected(CookieError::invalid_name);
        if (!valid_value(value)) return std::unexpected(CookieError::invalid_value);
        if (next.size() >= options_.max_cookies) return std::unexpected(CookieError::too_many_cookies);
        if (name.size() > options_.max_bytes - std::min(next_bytes, options_.max_bytes) ||
            value.size() > options_.max_bytes - std::min(next_bytes + name.size(), options_.max_bytes))
            return std::unexpected(CookieError::too_many_bytes);
        next_bytes += name.size() + value.size();
        next.push_back({std::string(name), std::string(value)});
        pos = stop + (end == std::string_view::npos ? 0 : 1);
    }
    cookies_ = std::move(next);
    bytes_ = next_bytes;
    return {};
}

std::optional<std::string_view> Cookies::first(std::string_view name) const& noexcept {
    for (const auto& cookie : cookies_) if (cookie.name == name) return cookie.value;
    return std::nullopt;
}

std::vector<std::string_view> Cookies::all(std::string_view name) const& {
    std::vector<std::string_view> result;
    for (const auto& cookie : cookies_) if (cookie.name == name) result.emplace_back(cookie.value);
    return result;
}

Result<std::string, CookieError> serialize(const SetCookie& cookie) {
    if (!valid_name(cookie.name)) return std::unexpected(CookieError::invalid_name);
    if (!valid_value(cookie.value)) return std::unexpected(CookieError::invalid_value);
    if (cookie.path && !valid_attribute(*cookie.path)) return std::unexpected(CookieError::invalid_attribute);
    if (cookie.domain && !valid_attribute(*cookie.domain)) return std::unexpected(CookieError::invalid_attribute);

    std::string out = cookie.name + "=" + cookie.value;
    if (cookie.path) out += "; Path=" + *cookie.path;
    if (cookie.domain) out += "; Domain=" + *cookie.domain;
    if (cookie.maxAge) {
        char buffer[32];
        auto [end, ec] = std::to_chars(buffer, buffer + sizeof buffer, *cookie.maxAge);
        if (ec != std::errc{}) return std::unexpected(CookieError::invalid_attribute);
        out += "; Max-Age=";
        out.append(buffer, end);
    }
    if (cookie.secure) out += "; Secure";
    if (cookie.httpOnly) out += "; HttpOnly";
    switch (cookie.sameSite) {
    case SameSite::unspecified: break;
    case SameSite::strict: out += "; SameSite=Strict"; break;
    case SameSite::lax: out += "; SameSite=Lax"; break;
    case SameSite::none: out += "; SameSite=None"; break;
    default: return std::unexpected(CookieError::invalid_attribute);
    }
    if (out.size() > 4096) return std::unexpected(CookieError::too_many_bytes);
    return out;
}

} // namespace cx::http
