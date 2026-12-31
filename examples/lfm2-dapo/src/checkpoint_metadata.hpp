// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "io.hpp"
#include <bit>

// The option parser reads the bounded metadata header. Loading the
// tensor archive and restoring the optimizer belong to checkpoint.hpp.
namespace dapo {
static_assert(std::endian::native == std::endian::little);
inline constexpr auto model_id = "LiquidAI/LFM2.5-350M";
inline constexpr auto model_revision = "9921cd4d82c0e3986887aa4b376f9446729ef8a3";

inline Json checkpoint_settings(const fs::path &file) {
    std::ifstream input(file, std::ios::binary);
    require(bool(input), "cannot open checkpoint " + file.string());
    std::uint64_t count;
    read_exact(input, &count, sizeof(count));
    require(count > 2 && count <= 16U << 20 && count % 8 == 0, "invalid checkpoint length");
    std::string bytes(count, ' ');
    read_exact(input, bytes.data(), count);
    auto header = parse(bytes, "checkpoint");
    auto config = parse(header.at("__metadata__").at("cx").string(), "checkpoint metadata");
    require(config.at("format").string() == "cx.dapo.v1" &&
                config.at("base_model").string() == model_id &&
                config.at("revision").string() == model_revision,
            "wrong checkpoint format or base revision");
    return config;
}
} // namespace dapo
