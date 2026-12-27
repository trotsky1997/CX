// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
#include <string_view>

namespace cx::fmt::detail {
// The formatter deliberately takes ownership exactly at an output gap.
// Preserve the counted bytes (including NUL), never retain the source view.
// The empty case needs no readable pointer; no implicit view constructor.
inline std::string own_format_bytes(std::string_view source) {
    if (source.empty()) return {};
    return std::string(source.data(), source.size());
}
inline void append_format_bytes(std::string& destination, std::string_view source) {
    if (!source.empty()) destination.append(source.data(), source.size());
}
} // namespace cx::fmt::detail
