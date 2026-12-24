#pragma once

#include "geometry.hpp"

namespace cx::gpui {

// The side on which a popup is placed relative to its anchor. Coordinates and
// dimensions are logical pixels, matching Rect and Size.
enum class PopupSide { below, above, right, left };
enum class PopupAlignment { start, center, end };

struct PopupLayoutOptions {
    PopupSide preferred_side{PopupSide::below};
    PopupAlignment alignment{PopupAlignment::start};
    float gap{};
    float viewport_padding{};
};

struct PopupLayout {
    // The full, requested popup geometry after placement and viewport shifting.
    Rect bounds{};
    // The portion that can be drawn and hit tested inside the viewport.
    Rect clip_bounds{};
    PopupSide side{PopupSide::below};
    bool clipped{};
};

// Positions a popup adjacent to anchor. If it does not fit on the preferred
// side, the opposite side is used when that provides more room. The result is
// shifted into the padded viewport; oversized popups retain their requested
// size and expose the visible portion through clip_bounds.
[[nodiscard]] PopupLayout layout_popup(Rect anchor, Size content_size, Rect viewport,
                                       PopupLayoutOptions options = {}) noexcept;

// Returns true when a finite pointer position lies outside the popup and its
// anchor. Half-open rectangle edge behavior matches geometry.hpp.
[[nodiscard]] bool popup_dismisses_outside(const PopupLayout& popup, Rect anchor,
                                           Point point) noexcept;

} // namespace cx::gpui
