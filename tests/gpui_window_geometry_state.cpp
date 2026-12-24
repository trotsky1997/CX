#include "cx/gpui/window_geometry_state.hpp"

#include <cassert>
#include <cmath>
#include <limits>
#include <vector>

using namespace cx::gpui;

namespace {

void expect_rect(Rect actual, Rect expected) {
    assert(std::fabs(actual.x - expected.x) < 0.001F);
    assert(std::fabs(actual.y - expected.y) < 0.001F);
    assert(std::fabs(actual.width - expected.width) < 0.001F);
    assert(std::fabs(actual.height - expected.height) < 0.001F);
}

std::vector<DisplayGeometry> displays() {
    return {
        {{0, 0, 1920, 1080}, {0, 0, 1920, 1040}, 1.0F},
        {{-1280, 0, 1280, 800}, {-1280, 0, 1280, 760}, 1.5F}
    };
}

void test_selection_and_fitting() {
    const auto monitors = displays();
    const auto left = fit_window_rect({-1200, 30, 600, 400}, monitors);
    assert(left && left->display_index == 1 && left->scale == 1.5F);
    expect_rect(left->rect, {-1200, 30, 600, 400});

    const auto overlap = fit_window_rect({-300, 20, 800, 400}, monitors);
    assert(overlap && overlap->display_index == 0);
    expect_rect(overlap->rect, {0, 20, 800, 400});

    const auto offscreen = fit_window_rect({-2000, 900, 400, 300}, monitors);
    assert(offscreen && offscreen->display_index == 1);
    expect_rect(offscreen->rect, {-1280, 460, 400, 300});

    const auto oversized = fit_window_rect({50, 50, 3000, 2000}, monitors);
    assert(oversized && oversized->display_index == 0);
    expect_rect(oversized->rect, {0, 0, 1920, 1040});
}

void test_invalid_inputs() {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    assert(!fit_window_rect({0, 0, 10, 10}, {}));
    assert(!fit_window_rect({nan, 0, 10, 10}, displays()));
    assert(!fit_window_rect({0, 0, 0, 10}, displays()));
    assert(!fit_window_rect({0, 0, 10, inf}, displays()));
    const std::vector<DisplayGeometry> monitors = {
        {{0, 0, 100, 100}, {}, 0},
        {{0, 0, 100, 100}, {}, nan},
        {{0, 0, -100, 100}, {}, 1},
        {{0, 0, 100, 100}, {200, 200, 10, 10}, 1},
        {{100, 0, 100, 100}, {}, 2}
    };
    const auto result = fit_window_rect({0, 0, 20, 20}, monitors);
    assert(result && result->display_index == 4 && result->scale == 2);
    expect_rect(result->rect, {100, 0, 20, 20});
}

void test_state() {
    const auto monitors = displays();
    WindowGeometryState state({-1100, 50, 700, 500});
    assert(!state.maximized());
    const auto maximum = state.maximize(monitors);
    assert(maximum && maximum->display_index == 1);
    assert(state.maximized());
    expect_rect(*state.current_rect(), {-1280, 0, 1280, 760});
    expect_rect(*state.restore_rect(), {-1100, 50, 700, 500});
    assert(state.maximize(monitors));
    assert(state.record_rect({-1280, 0, 1280, 760}));
    assert(!state.restore({}));
    assert(state.maximized());
    const auto restored = state.restore(monitors);
    assert(restored && !state.maximized());
    expect_rect(restored->rect, {-1100, 50, 700, 500});
    assert(state.record_rect({100, 100, 800, 600}));
    assert(!state.record_rect({0, 0, -1, 1}));
    expect_rect(*state.restore_rect(), {100, 100, 800, 600});
}

void test_display_removal() {
    WindowGeometryState state({-1100, 50, 700, 500});
    assert(state.maximize(displays()));
    const std::vector<DisplayGeometry> remaining = {displays().front()};
    const auto restored = state.restore(remaining);
    assert(restored && !state.maximized());
    expect_rect(restored->rect, {0, 50, 700, 500});
    WindowGeometryState empty_state;
    assert(!empty_state.current_rect());
    assert(!empty_state.maximize(remaining));
    assert(!empty_state.fit_restore(remaining));
    assert(empty_state.record_rect({20, 30, 100, 100}));
    assert(empty_state.fit_restore(remaining));
}

void test_ties_and_work_area() {
    const std::vector<DisplayGeometry> monitors = {
        {{0, 0, 100, 100}, {-10, 10, 110, 90}, 1},
        {{100, 0, 100, 100}, {}, 2}
    };
    const auto tie = fit_window_rect({90, 20, 20, 20}, monitors);
    assert(tie && tie->display_index == 0);
    expect_rect(tie->rect, {80, 20, 20, 20});
    const auto clipped = fit_window_rect({-10, 0, 30, 20}, monitors);
    assert(clipped);
    expect_rect(clipped->rect, {0, 10, 30, 20});
}

} // namespace

int main() {
    test_selection_and_fitting();
    test_invalid_inputs();
    test_state();
    test_display_removal();
    test_ties_and_work_area();
}
