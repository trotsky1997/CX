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
    assert(placed[1].bounds.x == 35 && placed[1].bounds.width == 52.5F);
    assert(placed[2].bounds.y == 122 && placed[2].bounds.height == 20);
    assert(placed[2].bounds.width >= 80);

    // Items outside either axis' tracks are not placed and do not size
    // otherwise valid tracks on the other axis.
    Grid valid_grid{{GridTrack::automatic(), GridTrack::fraction()},
                    {GridTrack::automatic(), GridTrack::fraction()}, 2, 3};
    const auto valid = layout_grid(valid_grid, {10, 20, 80, 90},
        {{0, 0, 1, 1, {10, 12}}, {1, 1, 0, 0, {5, 6}}});
    const auto mixed = layout_grid(valid_grid, {10, 20, 80, 90},
        {{2, 0, 1, 1, {100, 100}}, // Invalid row; valid column.
         {0, 0, 1, 1, {10, 12}},
         {0, 2, 1, 1, {100, 100}}, // Invalid column; valid row.
         {1, 0, 2, 1, {200, 200}}, // Invalid row span.
         {0, 1, 1, 2, {200, 200}}, // Invalid column span.
         {1, 1, 0, 0, {5, 6}}});
    assert(valid.size() == 2 && mixed.size() == valid.size());
    assert(mixed[0].item_index == 1 && mixed[1].item_index == 5);
    for (std::size_t i=0; i<valid.size(); ++i) {
        assert(mixed[i].bounds.x == valid[i].bounds.x);
        assert(mixed[i].bounds.y == valid[i].bounds.y);
        assert(mixed[i].bounds.width == valid[i].bounds.width);
        assert(mixed[i].bounds.height == valid[i].bounds.height);
    }
    assert(valid[0].bounds.width == 10 && valid[0].bounds.height == 12);
    assert(valid[1].bounds.x == 22 && valid[1].bounds.y == 35);
    assert(valid[1].bounds.width == 68 && valid[1].bounds.height == 75);

    Grid edge{{GridTrack::automatic()}, {GridTrack::automatic()},
              std::numeric_limits<float>::quiet_NaN(), -4};
    const auto safe = layout_grid(edge,
        {std::numeric_limits<float>::infinity(), -2, -10, 8},
        {{0, 0, 1, 1, {-5, std::numeric_limits<float>::infinity()}},
         {4, 0, 1, 1, {1, 1}}});
    assert(safe.size() == 1);
    assert(safe[0].bounds.x == 0 && safe[0].bounds.y == -2);
    assert(safe[0].bounds.width >= 0 && safe[0].bounds.height >= 0);
    assert(std::isfinite(safe[0].bounds.width));
}
