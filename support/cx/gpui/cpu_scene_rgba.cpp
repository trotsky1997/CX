#include "cpu_scene_rgba.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>
#include <vector>

namespace cx::gpui {
namespace {

struct Bounds {
    double left, top, right, bottom;
};

bool valid_rect(Rect r) noexcept {
    return std::isfinite(r.x) && std::isfinite(r.y) &&
           std::isfinite(r.width) && std::isfinite(r.height) &&
           r.width >= 0 && r.height >= 0;
}

Bounds bounds(Rect r) noexcept {
    return {r.x, r.y, double(r.x) + r.width, double(r.y) + r.height};
}

Bounds overlap(Bounds a, Bounds b) noexcept {
    return {std::max(a.left, b.left), std::max(a.top, b.top),
            std::min(a.right, b.right), std::min(a.bottom, b.bottom)};
}

// Bounds have already been intersected with the output viewport.
std::uint32_t pixel_edge(double edge, std::uint32_t limit) noexcept {
    return static_cast<std::uint32_t>(std::clamp(std::ceil(edge - 0.5),
                                                0.0, double(limit)));
}

unsigned channel(std::byte b) noexcept { return std::to_integer<unsigned>(b); }

void composite(std::byte* dst, Color src) noexcept {
    const unsigned sa = src.a;
    if (sa == 0) return;
    if (sa == 255) {
        dst[0] = std::byte{src.r}; dst[1] = std::byte{src.g};
        dst[2] = std::byte{src.b}; dst[3] = std::byte{255};
        return;
    }
    const unsigned da = channel(dst[3]);
    const unsigned sw = sa * 255;
    const unsigned dw = da * (255 - sa);
    const unsigned alpha = sw + dw;
    const unsigned colors[3] = {src.r, src.g, src.b};
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned value = (colors[i] * sw + channel(dst[i]) * dw + alpha / 2) / alpha;
        dst[i] = static_cast<std::byte>(value);
    }
    dst[3] = static_cast<std::byte>((alpha + 127) / 255);
}

} // namespace

bool render_cpu_scene_rgba(const Scene& scene, const ImageStore& images,
                           std::uint32_t width, std::uint32_t height,
                           Color background, Image& output, std::string& error,
                           std::size_t pixel_limit) {
    auto fail = [&](const char* message) { error = message; return false; };
    if (!scene.complete()) return fail("Incomplete scene clip stack");
    if (!width || !height) return fail("Output dimensions must be positive");
    const auto max_size = std::numeric_limits<std::size_t>::max();
    const auto w = static_cast<std::size_t>(width);
    const auto h = static_cast<std::size_t>(height);
    if (w > max_size / h || w * h > max_size / 4)
        return fail("Output dimensions overflow");
    if (!pixel_limit || w * h > pixel_limit)
        return fail("Output exceeds the CPU scene pixel limit");

    const ImageStore& store = scene.owned_image_store() ? *scene.owned_image_store() : images;
    try {
        Image frame{width, height, std::vector<std::byte>(w * h * 4)};
        for (std::size_t i = 0; i < frame.rgba.size(); i += 4) {
            frame.rgba[i] = std::byte{background.r};
            frame.rgba[i + 1] = std::byte{background.g};
            frame.rgba[i + 2] = std::byte{background.b};
            frame.rgba[i + 3] = std::byte{background.a};
        }
        std::vector<Bounds> clips{{0, 0, double(width), double(height)}};
        auto raster = [&](Rect rect, Color color, const Image* image, double opacity) {
            const Bounds original = bounds(rect);
            const Bounds area = overlap(original, clips.back());
            if (area.right <= area.left || area.bottom <= area.top) return;
            const auto x0 = pixel_edge(area.left, width);
            const auto x1 = pixel_edge(area.right, width);
            const auto y0 = pixel_edge(area.top, height);
            const auto y1 = pixel_edge(area.bottom, height);
            for (std::uint32_t y = y0; y < y1; ++y) {
                for (std::uint32_t x = x0; x < x1; ++x) {
                    Color src = color;
                    if (image) {
                        const double u = (double(x) + 0.5 - original.left) / rect.width;
                        const double v = (double(y) + 0.5 - original.top) / rect.height;
                        const auto ix = static_cast<std::uint32_t>(std::clamp(
                            std::floor(u * image->width), 0.0, double(image->width - 1)));
                        const auto iy = static_cast<std::uint32_t>(std::clamp(
                            std::floor(v * image->height), 0.0, double(image->height - 1)));
                        const auto offset = (std::size_t(iy) * image->width + ix) * 4;
                        const auto* p = image->rgba.data() + offset;
                        src = {static_cast<std::uint8_t>(channel(p[0])),
                               static_cast<std::uint8_t>(channel(p[1])),
                               static_cast<std::uint8_t>(channel(p[2])),
                               static_cast<std::uint8_t>(std::lround(channel(p[3]) * opacity))};
                    }
                    composite(frame.rgba.data() + (std::size_t(y) * width + x) * 4, src);
                }
            }
        };

        for (const auto& command : scene.commands()) {
            if (const auto* r = std::get_if<DrawRect>(&command)) {
                if (!valid_rect(r->bounds)) return fail("Invalid rectangle bounds");
                if (!std::isfinite(r->radius) || r->radius != 0)
                    return fail("Rounded rectangles are unsupported");
                raster(r->bounds, r->color, nullptr, 1);
            } else if (std::holds_alternative<DrawText>(command)) {
                return fail("Text rendering is unsupported");
            } else if (const auto* img = std::get_if<DrawImage>(&command)) {
                if (!valid_rect(img->bounds)) return fail("Invalid image bounds");
                if (!std::isfinite(img->opacity) || img->opacity < 0 || img->opacity > 1)
                    return fail("Image opacity must be finite and between zero and one");
                const Image* source = store.find(img->image);
                if (!source) return fail("Image ID not found");
                raster(img->bounds, {}, source, img->opacity);
            } else if (const auto* clip = std::get_if<PushClip>(&command)) {
                if (!valid_rect(clip->bounds)) return fail("Invalid clip bounds");
                clips.push_back(overlap(clips.back(), bounds(clip->bounds)));
            } else if (std::holds_alternative<PopClip>(command)) {
                if (clips.size() == 1) return fail("Clip stack underflow");
                clips.pop_back();
            }
        }
        if (clips.size() != 1) return fail("Incomplete scene clip stack");
        output = std::move(frame);
        error.clear();
        return true;
    } catch (const std::bad_alloc&) {
        return fail("CPU raster allocation failed");
    } catch (const std::length_error&) {
        return fail("CPU raster allocation exceeds container limits");
    }
}

} // namespace cx::gpui
