// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string_view>

namespace cx_sample {

[[nodiscard]] constexpr std::string_view greeting() noexcept {
    return "Hello from cx-sample-core";
}

} // namespace cx_sample
