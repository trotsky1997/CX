#pragma once

#include "scene.hpp"

#include <cstdint>
#include <cstddef>
#include <string>

namespace cx::gpui {

// Render synchronously into an owning, tightly packed, top-down RGBA8 image.
// Coordinates are in output pixels. Pixel centers determine coverage, with
// half-open rectangle bounds. Channels use straight alpha and source-over
// compositing in byte color space. Images use nearest-neighbor sampling.
//
// Caller integration: create an Image and a std::string, then call
// render_cpu_scene_rgba(scene, images, width, height, background, output, error).
// On success output owns the pixels and error is cleared. On failure output is
// unchanged and error describes the unsupported command or invalid input.
// The scene's retained image store takes precedence over images when present.
// All image IDs in that scene must refer to that store.
// Text and nonzero rectangle radii are explicitly unsupported.
// pixel_limit bounds allocation before any pixels are allocated; the default
// is 16 Mi pixels (64 MiB RGBA). Zero is rejected.
[[nodiscard]] bool render_cpu_scene_rgba(
    const Scene& scene, const ImageStore& images,
    std::uint32_t width, std::uint32_t height, Color background,
    Image& output, std::string& error,
    std::size_t pixel_limit = 16u * 1024u * 1024u);

} // namespace cx::gpui
