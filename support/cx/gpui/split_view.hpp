#pragma once

#include "geometry.hpp"
#include "layout.hpp"

#include <algorithm>
#include <cmath>

namespace cx::gpui {

// Geometry and interaction state for a two-pane split view. The divider is
// centered on the split coordinate; first_extent excludes divider_width.
struct SplitView {
    Axis axis{Axis::horizontal};
    float first_extent{240.0F};
    float first_min{0.0F};
    float second_min{0.0F};
    float divider_width{6.0F};

    bool dragging{};
    float drag_offset{};
    bool first_collapsed{};
    float restore_extent{240.0F};

    [[nodiscard]] float available_extent(Rect bounds) const noexcept {
        bounds = detail::normalized(bounds);
        const float total = axis == Axis::horizontal ? bounds.width : bounds.height;
        return std::max(0.0F, total - clean(divider_width));
    }

    // Clamps the first pane to its minimum while preserving both pane minima
    // whenever the available extent can fit them. In undersized bounds, both
    // panes share the available space without producing negative geometry.
    void set_extent(float requested, Rect bounds) noexcept {
        const float available = available_extent(bounds);
        const float first_minimum = clean(first_min);
        const float second_minimum = clean(second_min);
        const float lower = std::min(first_minimum, available);
        const float upper = std::max(lower, available - std::min(second_minimum, available));
        first_extent = std::clamp(clean(requested), lower, upper);
    }

    [[nodiscard]] Rect first_bounds(Rect bounds) const noexcept {
        bounds = detail::normalized(bounds);
        const float extent = effective_extent(bounds);
        if (axis == Axis::horizontal) return {bounds.x, bounds.y, extent, bounds.height};
        return {bounds.x, bounds.y, bounds.width, extent};
    }

    [[nodiscard]] Rect divider_bounds(Rect bounds) const noexcept {
        bounds = detail::normalized(bounds);
        const float width = std::min(clean(divider_width), axis == Axis::horizontal ? bounds.width : bounds.height);
        const float start = axis == Axis::horizontal ? bounds.x : bounds.y;
        const float position = start + effective_extent(bounds);
        if (axis == Axis::horizontal) return {position, bounds.y, width, bounds.height};
        return {bounds.x, position, bounds.width, width};
    }

    [[nodiscard]] Rect second_bounds(Rect bounds) const noexcept {
        bounds = detail::normalized(bounds);
        const float extent = effective_extent(bounds);
        const float width = std::min(clean(divider_width), axis == Axis::horizontal ? bounds.width : bounds.height);
        if (axis == Axis::horizontal) {
            const float x = bounds.x + extent + width;
            return {x, bounds.y, std::max(0.0F, bounds.x + bounds.width - x), bounds.height};
        }
        const float y = bounds.y + extent + width;
        return {bounds.x, y, bounds.width, std::max(0.0F, bounds.y + bounds.height - y)};
    }

    [[nodiscard]] bool begin_drag(Rect bounds, Point point) noexcept {
        if (!contains(divider_bounds(bounds), point)) return false;
        const float coordinate = axis == Axis::horizontal ? point.x : point.y;
        const float start = axis == Axis::horizontal ? bounds.x : bounds.y;
        drag_offset = coordinate - start - effective_extent(bounds);
        dragging = true;
        return true;
    }

    void drag_to(Rect bounds, Point point) noexcept {
        // Invalid pointer samples do not move or end an active divider drag.
        if (!dragging || !std::isfinite(point.x) || !std::isfinite(point.y)) return;
        const float coordinate = axis == Axis::horizontal ? point.x : point.y;
        const float start = axis == Axis::horizontal ? bounds.x : bounds.y;
        set_extent(coordinate - start - drag_offset, bounds);
    }

    void end_drag() noexcept { dragging = false; }

    void collapse_first(Rect bounds) noexcept {
        if (!first_collapsed) restore_extent = first_extent;
        first_collapsed = true;
        first_extent = 0.0F;
        (void)bounds;
    }

    void restore_first(Rect bounds) noexcept {
        if (!first_collapsed) return;
        first_collapsed = false;
        set_extent(restore_extent, bounds);
    }

private:
    [[nodiscard]] static float clean(float value) noexcept {
        return std::isfinite(value) ? std::max(0.0F, value) : 0.0F;
    }

    [[nodiscard]] float effective_extent(Rect bounds) const noexcept {
        if (first_collapsed) return 0.0F;
        const float available = available_extent(bounds);
        const float lower = std::min(clean(first_min), available);
        const float upper = std::max(lower, available - std::min(clean(second_min), available));
        return std::clamp(clean(first_extent), lower, upper);
    }
};

} // namespace cx::gpui
