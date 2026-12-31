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
// Borrow only from a live caller-owned lvalue. Consumption in the
// module formatter is synchronous; never retain this view across a
// mutation/reallocation of the source owner.
inline std::string_view borrow_format_bytes(const std::string& source) noexcept {
    return std::string_view(source.data(), source.size());
}
std::string_view borrow_format_bytes(std::string&&)=delete;
std::string_view borrow_format_bytes(const std::string&&)=delete;
} // namespace cx::fmt::detail
