// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

namespace dapo {
// The CUDA host compiler and the C++ driver can use different standard
// libraries. An adapter must start from the same weights on both hosts.
// Map exactly one mt19937_64 word to binary32, round ties to even, and
// keep the upper endpoint open. The intermediate integer is exactly
// representable in binary32, including a rounded carry into bit 24.
inline float adapter_unit(std::uint64_t word) {
    static_assert(std::numeric_limits<float>::is_iec559 &&
                  std::numeric_limits<float>::digits == 24);
    int width = int(std::bit_width(word));
    int shift = width > 24 ? width - 24 : 0;
    auto mantissa = std::uint32_t(word >> shift);
    if (shift) {
        auto half = std::uint64_t{1} << (shift - 1);
        auto tail = word & (2 * half - 1);
        if (tail > half || (tail == half && (mantissa & 1)))
            ++mantissa;
    }
    auto unit = std::ldexp(float(mantissa), shift - 64);
    return unit < 1.f ? unit : 0x1.fffffep-1f;
}

inline float adapter_weight(std::uint64_t word, float radius) {
    // Round the product before subtracting the radius, including on a
    // host compiler which contracts floating-point operations by default.
    volatile float scaled = adapter_unit(word) * (2.f * radius);
    return scaled - radius;
}
} // namespace dapo
