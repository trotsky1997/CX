// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include <cstddef>
#include <optional>
#include <random>
#include <utility>

namespace cx::test::detail {
template<class Container>
void seed_order(Container& values, std::optional<std::uint64_t> seed) {
    if (!seed) return;
    std::mt19937_64 random(*seed);
    for (std::size_t count = values.size(); count > 1; --count) {
        const auto index = static_cast<std::size_t>(random() % count);
        std::swap(values[count-1], values[index]);
    }
}
}
