#include "cx/gpui/popup_layout.hpp"

#include <cassert>
#include <cmath>

using namespace cx::gpui;

int main() {
    // Below placement aligns the popup's top-left to the anchor's bottom-left.
    const Rect viewport{0, 0, 300, 200};
    const Rect anchor{40, 30, 20, 10};
    auto result = layout_popup(anchor, {100, 60}, viewport);
    assert(result.side == PopupSide::below);
    assert(result.bounds.x == 40 && result.bounds.y == 40);
    assert(result.clip_bounds.width == 100 && result.clip_bounds.height == 60);
    assert(!result.clipped);

    // The preferred side flips when the opposite side has more room.
    result = layout_popup({260, 170, 20, 20}, {80, 50}, viewport,
                          {.preferred_side = PopupSide::below,
                           .alignment = PopupAlignment::end});
    assert(result.side == PopupSide::above);
    assert(result.bounds.x == 200 && result.bounds.y == 120);

    // Coordinates remain logical pixels; no device scale is applied here.
    result = layout_popup({10, 12, 8, 6}, {24, 18}, {0, 0, 80, 60});
    assert(result.bounds.x == 10 && result.bounds.y == 18);

    // An oversized popup remains the requested size, is bounded at the padded
    // viewport origin, and reports the visible portion as its clip rectangle.
    result = layout_popup({10, 10, 5, 5}, {120, 90}, {0, 0, 100, 70},
                          {.preferred_side = PopupSide::below,
                           .alignment = PopupAlignment::start,
                           .gap = 0,
                           .viewport_padding = 5});
    assert(result.bounds.x == 5 && result.bounds.y == 5);
    assert(result.bounds.width == 120 && result.bounds.height == 90);
    assert(result.clip_bounds.x == 5 && result.clip_bounds.y == 5);
    assert(result.clip_bounds.width == 90 && result.clip_bounds.height == 60);
    assert(result.clipped);
    assert(popup_dismisses_outside(result, {}, {6, 6}) == false);
    assert(popup_dismisses_outside(result, {}, {99, 69}));

    // Anchor interaction stays inside even when the popup is elsewhere.
    assert(!popup_dismisses_outside(result, {0, 0, 10, 10}, {5, 5}));
}
