#include "cx/gpui/grid.hpp"

#include <cassert>
#include <cmath>
#include <limits>
#include <vector>

using namespace cx::gpui;

int main() {
    Grid grid{{GridTrack::fixed(20), GridTrack::automatic(), GridTrack::fraction(1)},
              {GridTrack::automatic(), GridTrack::fraction(1)}, 5, 3};
    const std::vector<GridItem> items{
        {0, 0, 1, 1, {99, 99}}, // fixed track remains fixed
        {0, 1, 1, 1, {30, 10}},
        {1, 1, 1, 2, {80, 20}}};
    const auto placed = layout_grid(grid, {10, 20, 120, 60}, items);
    assert(placed.size() == 3);
    assert(placed[0].item_index == 0);
    assert(placed[0].bounds.x == 10 && placed[0].bounds.width == 20);
    assert(placed[1].bounds.x == 35 && placed[1].bounds.width == 30);
    assert(placed[2].bounds.y == 33 && placed[2].bounds.height == 20);
    assert(placed[2].bounds.width >= 80);

    Grid edge{{GridTrack::automatic()}, {GridTrack::automatic()},
              std::numeric_limits<float>::quiet_NaN(), -4};
    const auto safe = layout_grid(edge,
        {std::numeric_limits<float>::infinity(), -2, -10, 8},
        {{0, 0, 1, 1, {-5, std::numeric_limits<float>::infinity()}},
         {4, 0, 1, 1, {1, 1}}});
    assert(safe.size() == 1);
    assert(safe[0].bounds.x == 0 && safe[0].bounds.y == 0);
    assert(safe[0].bounds.width >= 0 && safe[0].bounds.height >= 0);
    assert(std::isfinite(safe[0].bounds.width));
}
