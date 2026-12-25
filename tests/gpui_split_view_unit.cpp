#include "cx/gpui/split_view.hpp"

#include <cassert>
#include <cmath>
#include <limits>

using namespace cx::gpui;

namespace {
bool near(float a, float b) { return std::fabs(a - b) < 0.001F; }
}

int main() {
    const Rect bounds{10.0F, 20.0F, 500.0F, 300.0F};
    SplitView split;
    split.axis = Axis::horizontal;
    split.first_extent = 200.0F;
    split.first_min = 100.0F;
    split.second_min = 120.0F;
    split.divider_width = 8.0F;

    Rect first = split.first_bounds(bounds);
    Rect divider = split.divider_bounds(bounds);
    Rect second = split.second_bounds(bounds);
    assert(near(first.x, 10.0F) && near(first.width, 200.0F));
    assert(near(divider.x, 210.0F) && near(divider.width, 8.0F));
    assert(near(second.x, 218.0F) && near(second.width, 292.0F));

    assert(split.begin_drag(bounds, Point{214.0F, 100.0F}));
    split.drag_to(bounds, Point{900.0F, 100.0F});
    assert(near(split.first_extent, 372.0F)); // second pane minimum is retained
    split.drag_to(bounds, Point{std::numeric_limits<float>::quiet_NaN(), 100.0F});
    assert(split.dragging && near(split.first_extent, 372.0F));
    split.drag_to(bounds, Point{214.0F, std::numeric_limits<float>::infinity()});
    assert(split.dragging && near(split.first_extent, 372.0F));
    split.drag_to(bounds, Point{-100.0F, 100.0F});
    assert(near(split.first_extent, 100.0F));
    split.end_drag();

    split.set_extent(240.0F, bounds);
    split.collapse_first(bounds);
    assert(near(split.first_bounds(bounds).width, 0.0F));
    assert(near(split.second_bounds(bounds).width, 492.0F));
    split.restore_first(bounds);
    assert(near(split.first_bounds(bounds).width, 240.0F));

    SplitView vertical;
    vertical.axis = Axis::vertical;
    vertical.first_extent = 80.0F;
    vertical.divider_width = 4.0F;
    const Rect vertical_bounds{5.0F, 7.0F, 100.0F, 200.0F};
    assert(near(vertical.first_bounds(vertical_bounds).height, 80.0F));
    assert(near(vertical.divider_bounds(vertical_bounds).y, 87.0F));
    assert(near(vertical.second_bounds(vertical_bounds).y, 91.0F));

    assert(vertical.begin_drag(vertical_bounds, Point{20.0F, 89.0F}));
    vertical.drag_to(vertical_bounds, Point{20.0F, 109.0F});
    assert(vertical.dragging && near(vertical.first_extent, 100.0F));
    vertical.drag_to(vertical_bounds, Point{20.0F, -std::numeric_limits<float>::infinity()});
    assert(vertical.dragging && near(vertical.first_extent, 100.0F));
    vertical.drag_to(vertical_bounds, Point{std::numeric_limits<float>::quiet_NaN(), 89.0F});
    assert(vertical.dragging && near(vertical.first_extent, 100.0F));
    vertical.drag_to(vertical_bounds, Point{20.0F, 89.0F});
    assert(vertical.dragging && near(vertical.first_extent, 80.0F));
    vertical.end_drag();
    vertical.set_extent(999.0F, Rect{0.0F, 0.0F, 100.0F, 30.0F});
    assert(near(vertical.first_extent, 26.0F));
    return 0;
}
