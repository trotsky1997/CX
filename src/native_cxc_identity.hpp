// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
namespace cx {
// The producer identity validator only accepts the known Linux x64
// Native target. Own its reported version, not a redundant per-value
// allocation for the single validated fixed target.
struct NativeCxcIdentity {
    std::string version;
    static constexpr const char* target_triple() noexcept {
        return "x86_64-linux";
    }
};
} // namespace cx
