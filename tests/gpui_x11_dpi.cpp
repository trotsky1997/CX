#include "../support/cx/gpui/x11_dpi.hpp"

#include <cassert>
#include <cmath>
#include <string_view>

int main() {
    using cx::gpui::x11::dpi_scale;
    const auto near = [](float actual, float expected) {
        return std::fabs(actual - expected) < 0.001f;
    };

    // A trimmed valid Xft.dpi value takes precedence over screen measurements.
    assert(near(dpi_scale(" 144.0\t", 1920, 500, 1080, 300), 1.5f));

    // Invalid and incomplete resource strings use the available physical axes.
    const float physical = ((1920.0f * 25.4f / 508.0f) +
                            (1080.0f * 25.4f / 286.0f)) / 2.0f / 96.0f;
    assert(near(dpi_scale("not-a-number", 1920, 508, 1080, 286), physical));
    assert(near(dpi_scale("", 1920, 508, 0, 286),
                (1920.0f * 25.4f / 508.0f) / 96.0f));

    // No usable physical measurements fall back to native 96 DPI.
    assert(near(dpi_scale({}, 0, 0, -1, 20), 1.0f));

    // Non-finite, zero, and trailing junk are not valid resource values.
    assert(near(dpi_scale("nan", 0, 0, 0, 0), 1.0f));
    assert(near(dpi_scale("0", 0, 0, 0, 0), 1.0f));
    assert(near(dpi_scale("120px", 0, 0, 0, 0), 1.0f));

    // Extremely small and large values are constrained to practical bounds.
    assert(near(dpi_scale("1", 0, 0, 0, 0), 0.5f));
    assert(near(dpi_scale("1000", 0, 0, 0, 0), 4.0f));
    assert(near(dpi_scale({}, 100000, 1, 100000, 1), 4.0f));
}
