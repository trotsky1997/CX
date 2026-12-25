#include "popup_layout.hpp"

#include <algorithm>
#include <cmath>

namespace cx::gpui {
namespace {

float nonnegative(float value) noexcept {
    return std::isfinite(value) ? std::max(0.0F, value) : 0.0F;
}

PopupSide opposite(PopupSide side) noexcept {
    switch (side) {
    case PopupSide::below: return PopupSide::above;
    case PopupSide::above: return PopupSide::below;
    case PopupSide::right: return PopupSide::left;
    case PopupSide::left: return PopupSide::right;
    }
    return PopupSide::below;
}

float available(PopupSide side, Rect anchor, Rect viewport) noexcept {
    switch (side) {
    case PopupSide::below: return std::max(0.0F, viewport.y + viewport.height - (anchor.y + anchor.height));
    case PopupSide::above: return std::max(0.0F, anchor.y - viewport.y);
    case PopupSide::right: return std::max(0.0F, viewport.x + viewport.width - (anchor.x + anchor.width));
    case PopupSide::left: return std::max(0.0F, anchor.x - viewport.x);
    }
    return 0.0F;
}

} // namespace

PopupLayout layout_popup(Rect anchor, Size content_size, Rect viewport,
                         PopupLayoutOptions options) noexcept {
    anchor = detail::normalized(anchor);
    viewport = detail::normalized(viewport);
    content_size.width = detail::nonnegative_dimension(content_size.width);
    content_size.height = detail::nonnegative_dimension(content_size.height);

    const float padding = nonnegative(options.viewport_padding);
    viewport = inset(viewport, {padding, padding, padding, padding});
    const float gap = nonnegative(options.gap);
    PopupSide side = options.preferred_side;
    const bool vertical = side == PopupSide::below || side == PopupSide::above;
    const float requested_extent = vertical ? content_size.height : content_size.width;
    const float preferred_room = available(side, anchor, viewport);
    // A preferred side that fits must not flip simply because the opposing
    // side has even more free space. Reserve the requested gap as well.
    if (requested_extent > preferred_room - gap &&
        available(opposite(side), anchor, viewport) > preferred_room)
        side = opposite(side);

    const auto aligned = [](float start, float extent, float size, PopupAlignment alignment) {
        if (alignment == PopupAlignment::center) return start + (extent - size) * 0.5F;
        if (alignment == PopupAlignment::end) return start + extent - size;
        return start;
    };

    float x = anchor.x;
    float y = anchor.y;
    switch (side) {
    case PopupSide::below:
        x = aligned(anchor.x, anchor.width, content_size.width, options.alignment);
        y = anchor.y + anchor.height + gap;
        break;
    case PopupSide::above:
        x = aligned(anchor.x, anchor.width, content_size.width, options.alignment);
        y = anchor.y - gap - content_size.height;
        break;
    case PopupSide::right:
        x = anchor.x + anchor.width + gap;
        y = aligned(anchor.y, anchor.height, content_size.height, options.alignment);
        break;
    case PopupSide::left:
        x = anchor.x - gap - content_size.width;
        y = aligned(anchor.y, anchor.height, content_size.height, options.alignment);
        break;
    }

    // Shifting also handles popups larger than the viewport: place their origin
    // at the viewport origin and let clip_bounds describe the visible portion.
    const float max_x = viewport.x + std::max(0.0F, viewport.width - content_size.width);
    const float max_y = viewport.y + std::max(0.0F, viewport.height - content_size.height);
    x = std::clamp(std::isfinite(x) ? x : viewport.x, viewport.x, max_x);
    y = std::clamp(std::isfinite(y) ? y : viewport.y, viewport.y, max_y);
    const Rect bounds{x, y, content_size.width, content_size.height};
    const Rect clip = intersect(bounds, viewport);
    return {bounds, clip, side,
            clip.width < bounds.width || clip.height < bounds.height};
}

bool popup_dismisses_outside(const PopupLayout& popup, Rect anchor, Point point) noexcept {
    if (!std::isfinite(point.x) || !std::isfinite(point.y)) return false;
    return !contains(popup.clip_bounds, point) && !contains(anchor, point);
}

} // namespace cx::gpui
