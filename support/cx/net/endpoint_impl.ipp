// SPDX-License-Identifier: Apache-2.0

#ifndef CX_NET_BUILDING_MODULE
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#endif

namespace cx::net {
namespace {

constexpr bool is_ascii_digit(char ch) noexcept {
    return ch >= '0' && ch <= '9';
}

constexpr std::optional<std::uint16_t> hex_digit_value(char ch) noexcept {
    if (ch >= '0' && ch <= '9') {
        return static_cast<std::uint16_t>(ch - '0');
    }
    if (ch >= 'a' && ch <= 'f') {
        return static_cast<std::uint16_t>(10 + (ch - 'a'));
    }
    if (ch >= 'A' && ch <= 'F') {
        return static_cast<std::uint16_t>(10 + (ch - 'A'));
    }
    return std::nullopt;
}

cx::Result<std::uint64_t, EndpointError> parse_bounded_decimal(
    std::string_view text,
    std::size_t base_offset,
    std::uint64_t max_value,
    EndpointErrorCode error_code) noexcept {
    if (text.empty()) {
        return std::unexpected(EndpointError{error_code, base_offset});
    }
    if (!is_ascii_digit(text[0])) {
        return std::unexpected(EndpointError{error_code, base_offset});
    }
    if (text.size() > 1 && text[0] == '0') {
        if (!is_ascii_digit(text[1])) {
            return std::unexpected(EndpointError{error_code, base_offset + 1});
        }
        return std::unexpected(EndpointError{error_code, base_offset});
    }
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (!is_ascii_digit(ch)) {
            return std::unexpected(EndpointError{error_code, base_offset + i});
        }
        const auto digit = static_cast<std::uint64_t>(ch - '0');
        if (value > (max_value - digit) / 10) {
            return std::unexpected(EndpointError{error_code, base_offset});
        }
        value = value * 10 + digit;
    }
    return value;
}

cx::Result<std::array<std::byte, 4>, EndpointError> parse_ipv4(
    std::string_view text,
    std::size_t base_offset,
    bool report_scope_error) noexcept {
    if (text.empty()) {
        return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset});
    }
    std::array<std::byte, 4> result{};
    std::size_t pos = 0;
    for (std::size_t octet = 0; octet < 4; ++octet) {
        if (pos >= text.size()) {
            return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset + pos});
        }
        std::size_t end = pos;
        while (end < text.size() && text[end] != '.') {
            if (report_scope_error && text[end] == '%') {
                return std::unexpected(EndpointError{EndpointErrorCode::invalid_scope, base_offset + end});
            }
            ++end;
        }
        auto parsed = parse_bounded_decimal(
            text.substr(pos, end - pos), base_offset + pos, 255, EndpointErrorCode::invalid_address);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        result[octet] = static_cast<std::byte>(*parsed);
        pos = end;
        if (octet < 3) {
            if (pos >= text.size() || text[pos] != '.') {
                return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset + pos});
            }
            ++pos;
        }
    }
    if (pos != text.size()) {
        return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset + pos});
    }
    return result;
}

cx::Result<std::array<std::byte, 16>, EndpointError> parse_ipv6(
    std::string_view text,
    std::size_t base_offset) noexcept {
    if (text.empty()) {
        return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset});
    }

    std::array<std::uint16_t, 8> groups{};
    std::size_t count = 0;
    std::optional<std::size_t> compress_pos;
    std::size_t pos = 0;

    if (text[0] == ':') {
        if (text.size() < 2 || text[1] != ':') {
            return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset});
        }
        compress_pos = 0;
        pos = 2;
    }

    while (pos < text.size()) {
        if (text[pos] == ':') {
            if (compress_pos.has_value()) {
                return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset + pos});
            }
            compress_pos = count;
            ++pos;
            if (pos < text.size() && text[pos] == ':') {
                return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset + pos});
            }
            continue;
        }

        const std::size_t colon = text.find(':', pos);
        const std::string_view token =
            (colon == std::string_view::npos) ? text.substr(pos) : text.substr(pos, colon - pos);

        if (token.find('.') != std::string_view::npos) {
            if (colon != std::string_view::npos) {
                return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset + colon});
            }
            const std::size_t max_before = compress_pos.has_value() ? 5 : 6;
            if (count > max_before) {
                return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset + pos});
            }
            auto ipv4 = parse_ipv4(token, base_offset + pos, false);
            if (!ipv4) {
                return std::unexpected(ipv4.error());
            }
            groups[count++] = static_cast<std::uint16_t>(
                (std::to_integer<std::uint16_t>((*ipv4)[0]) << 8) |
                std::to_integer<std::uint16_t>((*ipv4)[1]));
            groups[count++] = static_cast<std::uint16_t>(
                (std::to_integer<std::uint16_t>((*ipv4)[2]) << 8) |
                std::to_integer<std::uint16_t>((*ipv4)[3]));
            pos = text.size();
            break;
        }

        const std::size_t max_groups = compress_pos.has_value() ? 7 : 8;
        if (count >= max_groups) {
            return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset + pos});
        }

        std::uint16_t hextet = 0;
        for (std::size_t k = 0; k < token.size(); ++k) {
            const auto digit = hex_digit_value(token[k]);
            if (!digit || k >= 4) {
                return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset + pos + k});
            }
            hextet = static_cast<std::uint16_t>((hextet << 4) | *digit);
        }
        groups[count++] = hextet;

        if (colon == std::string_view::npos) {
            pos = text.size();
            break;
        }
        if (colon + 1 == text.size()) {
            return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset + colon});
        }
        pos = colon + 1;
    }

    if (!compress_pos.has_value() && count != 8) {
        return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, base_offset + text.size()});
    }

    std::array<std::byte, 16> out{};
    auto write_group = [&out](std::size_t idx, std::uint16_t val) noexcept {
        out[2 * idx] = static_cast<std::byte>((val >> 8) & 0xFFU);
        out[2 * idx + 1] = static_cast<std::byte>(val & 0xFFU);
    };

    if (compress_pos.has_value()) {
        const std::size_t before = *compress_pos;
        const std::size_t zeros = 8 - count;
        for (std::size_t i = 0; i < before; ++i) {
            write_group(i, groups[i]);
        }
        for (std::size_t i = before; i < count; ++i) {
            write_group(i + zeros, groups[i]);
        }
    } else {
        for (std::size_t i = 0; i < 8; ++i) {
            write_group(i, groups[i]);
        }
    }

    return out;
}

struct SpanWriter {
    std::span<char> out;
    std::size_t total = 0;

    void put(char ch) noexcept {
        if (total < out.size()) {
            out[total] = ch;
        }
        ++total;
    }

    void write_u32_dec(std::uint32_t value) noexcept {
        char buf[10];
        std::size_t len = 0;
        do {
            buf[len++] = static_cast<char>('0' + (value % 10));
            value /= 10;
        } while (value != 0);
        while (len > 0) {
            put(buf[--len]);
        }
    }

    void write_u16_hex(std::uint16_t value) noexcept {
        static constexpr char kHex[] = "0123456789abcdef";
        char buf[4];
        std::size_t len = 0;
        do {
            buf[len++] = kHex[value & 0xFU];
            value = static_cast<std::uint16_t>(value >> 4);
        } while (value != 0);
        while (len > 0) {
            put(buf[--len]);
        }
    }
};

} // namespace

cx::Result<Endpoint, EndpointError> Endpoint::parse(cx::TextView text) {
    const std::string_view input = text.utf8();
    if (input.empty()) {
        return std::unexpected(EndpointError{EndpointErrorCode::invalid_syntax, 0});
    }

    if (input[0] == '[') {
        std::size_t close_bracket = std::string_view::npos;
        for (std::size_t i = 1; i < input.size(); ++i) {
            if (input[i] == '[') {
                return std::unexpected(EndpointError{EndpointErrorCode::invalid_syntax, i});
            }
            if (input[i] == ']') {
                close_bracket = i;
                break;
            }
        }
        if (close_bracket == std::string_view::npos) {
            return std::unexpected(EndpointError{EndpointErrorCode::invalid_syntax, input.size()});
        }

        const std::string_view inside = input.substr(1, close_bracket - 1);
        if (inside.empty()) {
            return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, 1});
        }

        const std::size_t pct = inside.find('%');
        const std::string_view addr_part = (pct == std::string_view::npos) ? inside : inside.substr(0, pct);
        auto ipv6 = parse_ipv6(addr_part, 1);
        if (!ipv6) {
            return std::unexpected(ipv6.error());
        }

        std::uint32_t scope_id = 0;
        if (pct != std::string_view::npos) {
            const std::string_view scope_part = inside.substr(pct + 1);
            auto scope = parse_bounded_decimal(
                scope_part,
                1 + pct + 1,
                std::numeric_limits<std::uint32_t>::max(),
                EndpointErrorCode::invalid_scope);
            if (!scope) {
                return std::unexpected(scope.error());
            }
            scope_id = static_cast<std::uint32_t>(*scope);
        }

        const std::size_t after = close_bracket + 1;
        if (after >= input.size() || input[after] != ':') {
            return std::unexpected(EndpointError{EndpointErrorCode::invalid_syntax, after});
        }

        auto port = parse_bounded_decimal(
            input.substr(after + 1), after + 1, 65535, EndpointErrorCode::invalid_port);
        if (!port) {
            return std::unexpected(port.error());
        }

        return Endpoint::from_ipv6(*ipv6, static_cast<std::uint16_t>(*port), scope_id);
    }

    const std::size_t first_colon = input.find(':');
    if (first_colon == std::string_view::npos) {
        for (std::size_t i = 0; i < input.size(); ++i) {
            if (input[i] == '[' || input[i] == ']') {
                return std::unexpected(EndpointError{EndpointErrorCode::invalid_syntax, i});
            }
        }
        return std::unexpected(EndpointError{EndpointErrorCode::invalid_syntax, input.size()});
    }

    if (first_colon == 0) {
        if (input.size() > 1 && input[1] == ':') {
            return std::unexpected(EndpointError{EndpointErrorCode::invalid_syntax, 0});
        }
        return std::unexpected(EndpointError{EndpointErrorCode::invalid_address, 0});
    }

    const std::string_view addr_part = input.substr(0, first_colon);
    if (addr_part.find('.') == std::string_view::npos &&
        input.find(':', first_colon + 1) != std::string_view::npos) {
        return std::unexpected(EndpointError{EndpointErrorCode::invalid_syntax, 0});
    }

    for (std::size_t i = 0; i < addr_part.size(); ++i) {
        if (addr_part[i] == '[' || addr_part[i] == ']') {
            return std::unexpected(EndpointError{EndpointErrorCode::invalid_syntax, i});
        }
    }

    auto ipv4 = parse_ipv4(addr_part, 0, true);
    if (!ipv4) {
        return std::unexpected(ipv4.error());
    }

    auto port = parse_bounded_decimal(
        input.substr(first_colon + 1), first_colon + 1, 65535, EndpointErrorCode::invalid_port);
    if (!port) {
        return std::unexpected(port.error());
    }

    return Endpoint::from_ipv4(*ipv4, static_cast<std::uint16_t>(*port));
}

FormatResult Endpoint::format_into(std::span<char> output) const noexcept {
    SpanWriter w{output, 0};
    if (family_ == AddressFamily::ipv4) {
        for (std::size_t i = 0; i < 4; ++i) {
            if (i > 0) {
                w.put('.');
            }
            w.write_u32_dec(std::to_integer<std::uint32_t>(address_[i]));
        }
        w.put(':');
        w.write_u32_dec(port_);
    } else {
        std::array<std::uint16_t, 8> groups{};
        for (std::size_t i = 0; i < 8; ++i) {
            const auto hi = std::to_integer<std::uint16_t>(address_[2 * i]);
            const auto lo = std::to_integer<std::uint16_t>(address_[2 * i + 1]);
            groups[i] = static_cast<std::uint16_t>((hi << 8) | lo);
        }

        std::size_t best_start = 0;
        std::size_t best_len = 0;
        std::size_t cur_start = 0;
        std::size_t cur_len = 0;
        for (std::size_t i = 0; i < 8; ++i) {
            if (groups[i] == 0) {
                if (cur_len == 0) {
                    cur_start = i;
                }
                ++cur_len;
                if (cur_len > best_len) {
                    best_start = cur_start;
                    best_len = cur_len;
                }
            } else {
                cur_len = 0;
            }
        }
        if (best_len < 2) {
            best_len = 0;
        }

        w.put('[');
        for (std::size_t i = 0; i < 8;) {
            if (best_len >= 2 && i == best_start) {
                w.put(':');
                w.put(':');
                i += best_len;
                continue;
            }
            if (i > 0 && !(best_len >= 2 && i == best_start + best_len)) {
                w.put(':');
            }
            w.write_u16_hex(groups[i]);
            ++i;
        }
        if (scope_id_ != 0) {
            w.put('%');
            w.write_u32_dec(scope_id_);
        }
        w.put(']');
        w.put(':');
        w.write_u32_dec(port_);
    }

    return FormatResult{std::min(output.size(), w.total), w.total};
}

} // namespace cx::net
