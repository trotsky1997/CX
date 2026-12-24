// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/http/hpack.hpp>
#include <string_view>
namespace cx::http::hpack {
Result<Block> huffman_encode(std::string_view source, std::size_t max_bytes);
Result<std::string> huffman_decode(std::span<const std::uint8_t> encoded, std::size_t max_bytes);
}
