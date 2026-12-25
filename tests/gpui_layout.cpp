#include "../support/cx/gpui/layout.hpp"

#include <cassert>
#include <cmath>
#include <span>

using namespace cx::gpui;

namespace {

bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

} // namespace

int main() {
    {
        const LayoutItem items[] = {
            {{20, 10}, {10, 5}, {100, 100}, 1, 1, Alignment::stretch},
            {{20, 10}, {10, 5}, {100, 100}, 1, 1, Alignment::stretch},
        };
        LayoutOptions options;
        options.axis = Axis::horizontal;
        options.gap = 10;
        const auto rects = layout(Rect{0, 0, 110, 40}, items, options);
        assert(rects.size() == 2);
        assert(near(rects[0].width, 50));
        assert(near(rects[1].width, 50));
        assert(near(rects[1].x, 60));
        assert(near(rects[0].height, 40));
    }

    {
        const LayoutItem items[] = {
            {{10, 20}, {10, 10}, {100, 100}, 0, 1, Alignment::center},
            {{10, 20}, {10, 10}, {100, 100}, 0, 1, Alignment::end},
        };
        LayoutOptions options;
        options.axis = Axis::vertical;
        options.gap = 5;
        const auto rects = layout(Rect{0, 0, 60, 100}, items, options);
        assert(near(rects[0].y, 0));
        assert(near(rects[1].y, 25));
        assert(near(rects[0].x, 25));
        assert(near(rects[1].x, 50));
        assert(near(rects[0].height, 20));
    }

    {
        const LayoutItem items[] = {
            {{5, 8}, {5, 5}, {12, 12}, 3, 1, Alignment::stretch},
            {{5, 8}, {5, 5}, {100, 100}, 1, 1, Alignment::stretch},
        };
        LayoutOptions options;
        options.axis = Axis::horizontal;
        const auto rects = layout(Rect{0, 0, 40, 20}, items, options);
        assert(near(rects[0].width, 12));
        assert(near(rects[1].width, 28));
    }

    {
        const LayoutItem items[] = {
            {{30, 10}, {20, 5}, {100, 100}, 0, 1, Alignment::stretch},
            {{30, 10}, {20, 5}, {100, 100}, 0, 1, Alignment::stretch},
        };
        LayoutOptions options;
        options.axis = Axis::horizontal;
        const auto rects = layout(Rect{0, 0, 40, 20}, items, options);
        assert(near(rects[0].width, 20));
        assert(near(rects[1].width, 20));
    }

    {
        // Padding/gaps are reserved first, an unshrinkable item retains its
        // preferred extent, and saturated minima redistribute overflow.
        const LayoutItem items[] = {
            {{30, 20}, {25, 5}, {100, 100}, 0, 1, Alignment::stretch},
            {{30, 20}, {10, 5}, {100, 100}, 0, 1, Alignment::stretch},
            {{20, 20}, {5, 5}, {100, 100}, 0, 0, Alignment::stretch},
        };
        LayoutOptions options;
        options.axis = Axis::horizontal;
        options.padding = {2, 3, 2, 3};
        options.gap = 2;
        // Content width 64, usable width 60. First item hits 25,
        // second absorbs the rest, third remains 20.
        const auto exact = layout(Rect{10, 20, 70, 40}, items, options);
        assert(near(exact[0].x, 13) && near(exact[0].width, 25));
        assert(near(exact[1].x, 40) && near(exact[1].width, 15));
        assert(near(exact[2].x, 57) && near(exact[2].width, 20));
        assert(near(exact[0].y, 22) && near(exact[0].height, 36));

        // If minima plus an unshrinkable item cannot fit, sizes are
        // retained instead of violating item limits or becoming negative.
        const auto narrow = layout(Rect{10, 20, 45, 40}, items, options);
        assert(near(narrow[0].width, 25));
        assert(near(narrow[1].width, 10));
        assert(near(narrow[2].width, 20));
        assert(near(narrow[1].x, 40) && near(narrow[2].x, 52));
    }

    {
        const LayoutItem items[] = {{{20, 10}, {}, {100, 100}, 0, 1, Alignment::stretch}};
        const auto rects = layout(Rect{0, 0, 0, 0}, items);
        assert(rects.size() == 1);
        assert(rects[0].width >= 0 && rects[0].height >= 0);
    }

    {
        const std::span<const LayoutItem> no_items;
        assert(layout(Rect{0, 0, 10, 10}, no_items).empty());
    }
}

