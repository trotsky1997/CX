// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <span>

namespace cx::detail {
template<class Parts,class FormatResult>
constexpr void format_parts(std::span<char> buffer,const Parts& parts,FormatResult& result) noexcept {
        for (const auto part : parts) {
            for (std::size_t i = 0; i < part.size(); ++i) {
                if (result.written < buffer.size()) {
                    buffer[result.written] = part[i];
                    ++result.written;
                }
                ++result.required;
            }
        }
}
} // namespace cx::detail
