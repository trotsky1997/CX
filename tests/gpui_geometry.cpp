#include "support/cx/gpui/geometry.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>

int main() {
    using namespace cx::gpui;

    // Default aggregate values and alpha default.
    const Point point{};
    const Size size{};
    const Rect rect{};
    const Insets insets{};
    const Color color{};
    assert(point.x == 0.0F && point.y == 0.0F);
    assert(size.width == 0.0F && size.height == 0.0F);
    assert(rect.x == 0.0F && rect.y == 0.0F && rect.width == 0.0F && rect.height == 0.0F);
    assert(insets.top == 0.0F && insets.right == 0.0F && insets.bottom == 0.0F && insets.left == 0.0F);
    assert(color.r == 0 && color.g == 0 && color.b == 0 && color.a == 255);

    const Rect outer{0.0F, 0.0F, 10.0F, 8.0F};
    const Rect overlapping{6.0F, 3.0F, 8.0F, 9.0F};
    const Rect clipped = intersect(outer, overlapping);
    assert(clipped.x == 6.0F && clipped.y == 3.0F);
    assert(clipped.width == 4.0F && clipped.height == 5.0F);

    const Rect disjoint = intersect(outer, Rect{20.0F, 30.0F, 2.0F, 2.0F});
    assert(empty(disjoint));
    assert(disjoint.width == 0.0F && disjoint.height == 0.0F);
    assert(empty(Rect{1.0F, 2.0F, 0.0F, 5.0F}));
    assert(empty(Rect{1.0F, 2.0F, -3.0F, 5.0F}));

    const Rect joined = unite(outer, overlapping);
    assert(joined.x == 0.0F && joined.y == 0.0F);
    assert(joined.width == 14.0F && joined.height == 12.0F);
    const Rect joined_empty = unite(outer, Rect{100.0F, 100.0F, 0.0F, 1.0F});
    assert(joined_empty.x == outer.x && joined_empty.y == outer.y);
    assert(joined_empty.width == outer.width && joined_empty.height == outer.height);

    const Rect padded = inset(outer, Insets{1.0F, 2.0F, 3.0F, 4.0F});
    assert(padded.x == 4.0F && padded.y == 1.0F);
    assert(padded.width == 4.0F && padded.height == 4.0F);
    const Rect over_inset = inset(outer, Insets{9.0F, 5.0F, 2.0F, 6.0F});
    assert(over_inset.width == 0.0F && over_inset.height == 0.0F);
    assert(inset(Rect{0.0F, 0.0F, 5.0F, 5.0F}, Insets{-1.0F, 0.0F, 0.0F, 0.0F}).height == 5.0F);

    const Rect moved = translated(outer, Point{2.5F, -1.0F});
    assert(moved.x == 2.5F && moved.y == -1.0F);
    assert(moved.width == outer.width && moved.height == outer.height);

    assert(contains(outer, Point{0.0F, 0.0F}));
    assert(contains(outer, Point{9.999F, 7.999F}));
    assert(!contains(outer, Point{10.0F, 4.0F}));
    assert(!contains(outer, Point{4.0F, 8.0F}));
    assert(!contains(Rect{0.0F, 0.0F, -1.0F, 2.0F}, Point{0.0F, 0.0F}));

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    // The hit-test contract rejects invalid coordinates rather than
    // snapping them to zero, which could select an actual UI target.
    assert(!contains(outer, Point{nan, 2.0F}));
    assert(!contains(outer, Point{2.0F, nan}));
    assert(!contains(outer, Point{inf, 2.0F}));
    assert(!contains(outer, Point{2.0F, -inf}));
    assert(!outer.contains(nan, 2.0) && !outer.contains(2.0, inf));
    const Rect crossing_origin{-5.0F, -5.0F, 10.0F, 10.0F};
    assert(contains(crossing_origin, Point{0.0F, 0.0F}));
    assert(!contains(crossing_origin, Point{nan, nan}));
    assert(!contains(crossing_origin, Point{-inf, 0.0F}));
    assert(crossing_origin.contains(0.0, 0.0));
    assert(!crossing_origin.contains(0.0, -inf));
    assert(empty(Rect{nan, 0.0F, inf, 4.0F}));
    const Rect safe = intersect(Rect{nan, 0.0F, inf, 4.0F}, outer);
    assert(std::isfinite(safe.x) && std::isfinite(safe.y));
    assert(std::isfinite(safe.width) && std::isfinite(safe.height));

    const Color explicit_color{12, 34, 56, 78};
    assert(explicit_color.r == 12 && explicit_color.g == 34 && explicit_color.b == 56 && explicit_color.a == 78);
    return 0;
}
