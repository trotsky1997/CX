// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <cstdint>
namespace cx {
struct WasmMemoryPlan {
    std::uint64_t initial = 0, maximum = 0, stack = 0;
    Strings linker;
};

// These target IDs all use wasm32. Zero retains the existing unspecified
// option sentinel. A memory32 linear memory cannot exceed 65,536 64-KiB pages.
inline WasmMemoryPlan wasm32_memory_plan(const Json &config) {
    const auto amount = [&](const char *key, const char *label) -> std::uint64_t {
        if (!config.contains(key)) return 0;
        const auto &value = config.at(key);
        if (!value.is_number_integer() || (!value.is_number_unsigned() && value.get<std::int64_t>() < 0))
            fail("wasm", string(label) + " must be a nonnegative integer byte count");
        return value.get<std::uint64_t>();
    };
    WasmMemoryPlan plan;
    plan.initial = amount("initialMemory", "initial-memory");
    plan.maximum = amount("maxMemory", "max-memory");
    plan.stack = amount("stackSize", "stack-size");
    constexpr std::uint64_t page = 65536, limit = page * page;
    if (plan.initial > limit || plan.maximum > limit)
        fail("wasm", "initial-memory and max-memory cannot exceed 4294967296 bytes for wasm32");
    if (plan.initial % page || plan.maximum % page || (plan.maximum && plan.maximum < plan.initial))
        fail("wasm", "initial-memory and max-memory must be ordered multiples of 65536 bytes");
    if (plan.stack % 16 || plan.stack >= limit || (plan.initial && plan.stack >= plan.initial))
        fail("wasm", "stack-size must be 16-byte aligned and smaller than initial-memory");
    if (plan.initial)
        plan.linker.emplace_back("-Wl,--initial-memory=" + std::to_string(plan.initial));
    if (plan.maximum)
        plan.linker.emplace_back("-Wl,--max-memory=" + std::to_string(plan.maximum));
    if (plan.stack)
        plan.linker.emplace_back("-Wl,-z,stack-size=" + std::to_string(plan.stack));
    return plan;
}
} // namespace cx
