// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>

namespace cxrt {
enum class DispatchFailure : std::uint8_t { invalid_action, callback_failed };
struct DispatchError {
    DispatchFailure kind;
    std::uint64_t index;
};
} // namespace cxrt
