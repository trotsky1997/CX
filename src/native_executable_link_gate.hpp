// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string_view>

namespace cx {
// This is a shape gate, not the physical link proof. Both admitted executable
// kinds still require the same CXC driver and its checked link receipt.
constexpr bool native_executable_link_gate(std::string_view kind,bool strip_requested,
                                          bool actual_native_driver) noexcept {
    return (kind=="app" || kind=="test") && !strip_requested && actual_native_driver;
}
}
