// SPDX-License-Identifier: Apache-2.0
export module aurora.math;

export namespace aurora {
// Linear interpolation of two byte intensities with integer rounding.
constexpr unsigned blend(unsigned a, unsigned b, unsigned weight) {
    weight &= 255u;
    return ((a & 255u) * (255u - weight) + (b & 255u) * weight + 127u) / 255u;
}
}
