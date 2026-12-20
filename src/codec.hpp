// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace cx {
std::string hex_bytes(std::string_view bytes);
std::string base64(std::string_view bytes);
// RFC 4648 section 4. Only accept the canonical padded spelling, without whitespace.
std::optional<std::string> unbase64(std::string_view text, std::size_t limit);
} // namespace cx
