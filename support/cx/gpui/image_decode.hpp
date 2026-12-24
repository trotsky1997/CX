#pragma once

#include "image.hpp"

#include <cstddef>
#include <optional>
#include <span>

namespace cx::gpui {

// Decodes caller-owned bytes into tightly packed RGBA8 pixels. Both dimensions
// and the output size are bounded before allocation. BMP BI_RGB 32-bit input
// preserves its stored alpha byte; 24-bit BMP and PPM pixels are opaque.
// PPM accepts binary P6 with maxval 255. Malformed or unsupported input returns
// nullopt. No filesystem or external image access is performed.
[[nodiscard]] std::optional<Image> decode_image(
    std::span<const std::byte> encoded,
    std::size_t max_output_bytes = ImageStore::default_byte_budget);

} // namespace cx::gpui
