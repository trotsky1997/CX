#pragma once
// SPDX-License-Identifier: Apache-2.0
// Native Linux x86-64 scalar profile. No hosted standard library dependency.
namespace cx {
inline constexpr bool scalar_i32_in_range(int value, int lower, int upper) noexcept {
    return lower <= value && value <= upper;
}
inline constexpr bool scalar_u32_in_range(unsigned int value, unsigned int lower, unsigned int upper) noexcept {
    return lower <= value && value <= upper;
}
// These are the same guards used by the checked arithmetic implementation.
// The intermediate limit arithmetic is itself representable. These three
// arithmetic guards are runtime functions and remain subject to Native CFG
// integer-rule checks; no constant-evaluation property is promised here.
inline bool scalar_i32_add_allowed(int a, int b) noexcept {
    if (b > 0) return a <= 2147483647 - b;
    if (b < 0) return a >= (-2147483647 - 1) - b;
    return true;
}
inline bool scalar_i32_sub_allowed(int a, int b) noexcept {
    if (b > 0) return a >= (-2147483647 - 1) + b;
    if (b < 0) return a <= 2147483647 + b;
    return true;
}
inline bool scalar_u32_add_allowed(unsigned int a, unsigned int b) noexcept {
    return a <= 4294967295u - b;
}
inline constexpr bool scalar_u32_sub_allowed(unsigned int a, unsigned int b) noexcept {
    return a >= b;
}
inline constexpr bool scalar_i32_from_u32_allowed(unsigned int a) noexcept {
    return a <= 2147483647u;
}
inline constexpr bool scalar_u32_from_i32_allowed(int a) noexcept {
    return a >= 0;
}
} // namespace cx

