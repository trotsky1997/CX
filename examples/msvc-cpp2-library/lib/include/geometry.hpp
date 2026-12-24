// SPDX-License-Identifier: Apache-2.0
#pragma once

namespace geometry {

struct Point {
    double x;
    double y;
};

// Returns the Euclidean distance between two points.
double distance(Point a, Point b);

// Returns the area of the triangle, regardless of vertex order.
double triangle_area(Point a, Point b, Point c);

} // namespace geometry
