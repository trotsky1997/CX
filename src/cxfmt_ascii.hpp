// SPDX-License-Identifier: Apache-2.0
#pragma once

namespace cx::fmt::detail {
// Formatter token/fence syntax is ASCII. These unsigned-byte predicates
// deliberately have C-locale byte semantics, independent of ambient locale.
constexpr bool formatter_ascii_space(unsigned char c) noexcept {
    return c==0x20u || (c>=0x09u && c<=0x0du);
}
constexpr bool formatter_ascii_lower(unsigned char c) noexcept { return c>=0x61u && c<=0x7au; }
constexpr bool formatter_ascii_upper(unsigned char c) noexcept { return c>=0x41u && c<=0x5au; }
constexpr bool formatter_ascii_digit(unsigned char c) noexcept { return c>=0x30u && c<=0x39u; }
constexpr bool formatter_ascii_alpha(unsigned char c) noexcept {
    return formatter_ascii_lower(c) || formatter_ascii_upper(c);
}
constexpr bool formatter_ascii_alnum(unsigned char c) noexcept {
    return formatter_ascii_alpha(c) || formatter_ascii_digit(c);
}
constexpr unsigned char formatter_ascii_fold_lower(unsigned char c) noexcept {
    return formatter_ascii_upper(c) ? static_cast<unsigned char>(c+0x20u) : c;
}
} // namespace cx::fmt::detail
