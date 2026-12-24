// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string_view>

namespace demo {
[[nodiscard]] constexpr std::string_view greeting() noexcept {
    return "Hello from the CPS package";
}
} // namespace demo
