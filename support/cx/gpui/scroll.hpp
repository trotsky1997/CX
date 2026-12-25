#pragma once

#include "geometry.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace cx::gpui {

// A logical-pixel scroll model. Content coordinates are local to the content
// origin; viewport coordinates are local to the viewport origin.
class ScrollViewport {
public:
    struct ScrollbarThumb {
        float position{}; // Offset along the track, in logical pixels.
        float length{};   // Thumb length, in logical pixels.
    };

    void set_viewport_size(Size size) noexcept {
        viewport_ = normalized_size(size);
        clamp_offsets();
    }

    void set_content_size(Size size) noexcept {
        content_ = normalized_size(size);
        clamp_offsets();
    }

    [[nodiscard]] Size viewport_size() const noexcept { return viewport_; }
    [[nodiscard]] Size content_size() const noexcept { return content_; }
    [[nodiscard]] Point offset() const noexcept { return offset_; }

    [[nodiscard]] float max_offset_x() const noexcept {
        return std::max(0.0F, content_.width - viewport_.width);
    }
    [[nodiscard]] float max_offset_y() const noexcept {
        return std::max(0.0F, content_.height - viewport_.height);
    }

    void set_offset(Point offset) noexcept {
        offset_.x = clamp_component(offset.x, max_offset_x());
        offset_.y = clamp_component(offset.y, max_offset_y());
    }

    // Adds a logical-pixel delta. Wheel input can use this directly after its
    // platform-independent wheel amount has been converted to pixels.
    void scroll_by(Point delta) noexcept {
        set_offset({safe_add(offset_.x, finite_or_zero(delta.x)),
                    safe_add(offset_.y, finite_or_zero(delta.y))});
    }

    [[nodiscard]] Point content_to_viewport(Point point) const noexcept {
        return {safe_add(finite_or_zero(point.x), -offset_.x),
                safe_add(finite_or_zero(point.y), -offset_.y)};
    }

    [[nodiscard]] Point viewport_to_content(Point point) const noexcept {
        return {safe_add(finite_or_zero(point.x), offset_.x),
                safe_add(finite_or_zero(point.y), offset_.y)};
    }

    // Keeps the child visible where possible. For a child larger than the
    // viewport, its leading edge is aligned, making the result deterministic.
    // An axis without a positive child extent or viewport extent stays put.
    void ensure_visible(Rect child) noexcept {
        child = normalized_rect(child);
        offset_.x = ensure_axis(offset_.x, child.x, child.width, viewport_.width, max_offset_x());
        offset_.y = ensure_axis(offset_.y, child.y, child.height, viewport_.height, max_offset_y());
    }

    [[nodiscard]] float horizontal_visible_fraction() const noexcept {
        return visible_fraction(content_.width, viewport_.width);
    }
    [[nodiscard]] float vertical_visible_fraction() const noexcept {
        return visible_fraction(content_.height, viewport_.height);
    }

    // Empty/invalid tracks and non-scrollable axes have no thumb. The minimum
    // is clamped to the track length; returned position and length stay in it.
    [[nodiscard]] std::optional<ScrollbarThumb> horizontal_thumb(
        float track_length, float minimum_thumb_length = 0.0F) const noexcept {
        return thumb(content_.width, viewport_.width, offset_.x, track_length, minimum_thumb_length);
    }
    [[nodiscard]] std::optional<ScrollbarThumb> vertical_thumb(
        float track_length, float minimum_thumb_length = 0.0F) const noexcept {
        return thumb(content_.height, viewport_.height, offset_.y, track_length, minimum_thumb_length);
    }

    // Set one axis from a thumb's leading-edge position in track coordinates.
    // Clamp finite positions to the available travel. Invalid positions,
    // missing thumbs and zero travel leave the axis unchanged.
    [[nodiscard]] bool scroll_to_horizontal_thumb(
        float position, float track_length, float minimum_thumb_length = 0.0F) noexcept {
        return scroll_to_thumb(offset_.x, content_.width, viewport_.width,
                               position, track_length, minimum_thumb_length);
    }
    [[nodiscard]] bool scroll_to_vertical_thumb(
        float position, float track_length, float minimum_thumb_length = 0.0F) noexcept {
        return scroll_to_thumb(offset_.y, content_.height, viewport_.height,
                               position, track_length, minimum_thumb_length);
    }

private:
    Size viewport_{};
    Size content_{};
    Point offset_{};

    [[nodiscard]] static float finite_or_zero(float value) noexcept {
        return std::isfinite(value) ? value : 0.0F;
    }
    [[nodiscard]] static float nonnegative(float value) noexcept {
        return std::max(0.0F, finite_or_zero(value));
    }
    [[nodiscard]] static Size normalized_size(Size size) noexcept {
        return {nonnegative(size.width), nonnegative(size.height)};
    }
    [[nodiscard]] static Rect normalized_rect(Rect rect) noexcept {
        return {finite_or_zero(rect.x), finite_or_zero(rect.y),
                nonnegative(rect.width), nonnegative(rect.height)};
    }
    [[nodiscard]] static float safe_add(float lhs, float rhs) noexcept {
        const float result = lhs + rhs;
        return std::isfinite(result) ? result : (rhs < 0.0F ? -std::numeric_limits<float>::max()
                                                              : std::numeric_limits<float>::max());
    }
    [[nodiscard]] static float clamp_component(float value, float maximum) noexcept {
        return std::clamp(finite_or_zero(value), 0.0F, maximum);
    }
    void clamp_offsets() noexcept {
        offset_.x = clamp_component(offset_.x, max_offset_x());
        offset_.y = clamp_component(offset_.y, max_offset_y());
    }
    [[nodiscard]] static float ensure_axis(float offset, float start, float extent,
                                           float viewport, float maximum) noexcept {
        if (extent <= 0.0F || viewport <= 0.0F) return clamp_component(offset, maximum);
        const float end = safe_add(start, extent);
        float next = offset;
        if (start < offset) next = start;
        else if (end > safe_add(offset, viewport))
            next = extent > viewport ? start : end - viewport;
        return clamp_component(next, maximum);
    }
    [[nodiscard]] static float visible_fraction(float content, float viewport) noexcept {
        if (content <= 0.0F) return 1.0F;
        return std::clamp(viewport / content, 0.0F, 1.0F);
    }
    [[nodiscard]] static std::optional<ScrollbarThumb> thumb(
        float content, float viewport, float offset, float track, float minimum) noexcept {
        track = nonnegative(track);
        minimum = nonnegative(minimum);
        if (track <= 0.0F || content <= viewport || content <= 0.0F || viewport <= 0.0F)
            return std::nullopt;
        const float length = std::clamp(track * (viewport / content), std::min(minimum, track), track);
        const float travel = track - length;
        const float max_offset = content - viewport;
        const float position = max_offset > 0.0F ? travel * (clamp_component(offset, max_offset) / max_offset) : 0.0F;
        return ScrollbarThumb{position, length};
    }
    [[nodiscard]] static bool scroll_to_thumb(
        float& offset, float content, float viewport, float position, float track,
        float minimum) noexcept {
        if (!std::isfinite(position)) return false;
        const auto geometry = thumb(content, viewport, offset, track, minimum);
        if (!geometry) return false;
        const float travel = track - geometry->length;
        if (travel <= 0.0F) return false;
        const float fraction = std::clamp(position, 0.0F, travel) / travel;
        offset = fraction * (content - viewport);
        return true;
    }

};

} // namespace cx::gpui
