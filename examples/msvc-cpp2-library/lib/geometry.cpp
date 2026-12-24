// SPDX-License-Identifier: Apache-2.0
#include "geometry.hpp"
#include <cmath>

namespace geometry {

double distance(Point a, Point b) {
    return std::hypot(b.x - a.x, b.y - a.y);
}

double triangle_area(Point a, Point b, Point c) {
    const double cross = (b.x - a.x) * (c.y - a.y)
                       - (b.y - a.y) * (c.x - a.x);
    return std::abs(cross) * 0.5;
}

} // namespace geometry

// Optional source-only unit tests. Define GEOMETRY_TESTS when compiling this
// file as a standalone test executable with assertions enabled.
#ifdef GEOMETRY_TESTS
#include <cassert>

int main() {
    const geometry::Point origin{0.0, 0.0};
    const geometry::Point x{3.0, 0.0};
    const geometry::Point y{0.0, 4.0};

    assert(geometry::distance(origin, origin) == 0.0);
    assert(geometry::distance(x, y) == 5.0);
    assert(geometry::distance(y, x) == 5.0);
    assert(geometry::triangle_area(origin, x, y) == 6.0);
    assert(geometry::triangle_area(origin, y, x) == 6.0);
    assert(geometry::triangle_area(origin, x, {6.0, 0.0}) == 0.0);
}
#endif
