#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <stop_token>
#include <string_view>

namespace demo {
inline std::optional<std::uint64_t> sum(std::string_view backend, std::span<const std::uint8_t> pixels,
                                        std::stop_token stop = {}) {
    std::uint64_t total = 0;
    if (backend != "scalar" && backend != "unrolled") return std::nullopt;
    std::size_t i = 0;
    if (backend == "unrolled") {
        for (; i + 4 <= pixels.size(); i += 4) {
            if (i % 256 == 0 && stop.stop_requested()) return std::nullopt;
            total += static_cast<std::uint64_t>(pixels[i]) + pixels[i + 1] + pixels[i + 2] + pixels[i + 3];
        }
    }
    for (; i < pixels.size(); ++i) {
        if (i % 256 == 0 && stop.stop_requested()) return std::nullopt;
        total += pixels[i];
    }
    return total;
}
} // namespace demo
