// SPDX-License-Identifier: Apache-2.0
#pragma once
namespace cx::detail {
// RFC 6901 array-index digits (also RFC 8259 decimal digits).
// Byte classification only, deliberately not a locale/cctype surface.
[[nodiscard]] constexpr bool json_ascii_digit(unsigned char byte) noexcept {
    return byte>=0x30u && byte<=0x39u;
}
}
