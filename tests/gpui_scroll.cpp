#include "../support/cx/gpui/scroll.hpp"

#include <cassert>
#include <cmath>
#include <limits>

using cx::gpui::Point;
using cx::gpui::Rect;
using cx::gpui::ScrollViewport;
using cx::gpui::Size;

namespace {

bool near(float a, float b) { return std::fabs(a - b) < 0.001F; }

void bounds_and_clipping() {
    ScrollViewport scroll;
    scroll.set_viewport_size({100.0F, 80.0F});
    scroll.set_content_size({300.0F, 200.0F});
    scroll.set_offset({500.0F, -20.0F});
    assert(near(scroll.offset().x, 200.0F));
    assert(near(scroll.offset().y, 0.0F));

    scroll.scroll_by({-30.0F, 500.0F});
    assert(near(scroll.offset().x, 170.0F));
    assert(near(scroll.offset().y, 120.0F));
    scroll.set_content_size({50.0F, 40.0F});
    assert(near(scroll.offset().x, 0.0F));
    assert(near(scroll.offset().y, 0.0F));

    scroll.set_content_size({300.0F, 200.0F});
    scroll.set_offset({std::numeric_limits<float>::infinity(), 25.0F});
    assert(near(scroll.offset().x, 0.0F));
    assert(near(scroll.offset().y, 25.0F));
    scroll.set_viewport_size({-1.0F, std::numeric_limits<float>::quiet_NaN()});
    assert(near(scroll.viewport_size().width, 0.0F));
    assert(near(scroll.viewport_size().height, 0.0F));
}

void coordinate_transforms() {
    ScrollViewport scroll;
    scroll.set_viewport_size({100.0F, 100.0F});
    scroll.set_content_size({400.0F, 300.0F});
    scroll.set_offset({45.0F, 70.0F});
    const Point view = scroll.content_to_viewport({80.0F, 120.0F});
    assert(near(view.x, 35.0F) && near(view.y, 50.0F));
    const Point content = scroll.viewport_to_content(view);
    assert(near(content.x, 80.0F) && near(content.y, 120.0F));
}

void ensure_visible_and_resize() {
    ScrollViewport scroll;
    scroll.set_viewport_size({100.0F, 80.0F});
    scroll.set_content_size({500.0F, 400.0F});
    scroll.ensure_visible({450.0F, 350.0F, 40.0F, 30.0F});
    assert(near(scroll.offset().x, 390.0F));
    assert(near(scroll.offset().y, 300.0F));

    scroll.ensure_visible({200.0F, 160.0F, 250.0F, 200.0F});
    assert(near(scroll.offset().x, 200.0F));
    assert(near(scroll.offset().y, 160.0F));

    scroll.set_viewport_size({300.0F, 250.0F});
    assert(near(scroll.offset().x, 200.0F));
    scroll.set_viewport_size({600.0F, 500.0F});
    assert(near(scroll.offset().x, 0.0F));
    assert(near(scroll.offset().y, 0.0F));
}

void fractions_and_thumbs() {
    ScrollViewport scroll;
    scroll.set_viewport_size({100.0F, 50.0F});
    scroll.set_content_size({400.0F, 200.0F});
    assert(near(scroll.horizontal_visible_fraction(), 0.25F));
    assert(near(scroll.vertical_visible_fraction(), 0.25F));
    auto horizontal = scroll.horizontal_thumb(100.0F, 20.0F);
    auto vertical = scroll.vertical_thumb(80.0F, 10.0F);
    assert(horizontal && near(horizontal->length, 25.0F) && near(horizontal->position, 0.0F));
    assert(vertical && near(vertical->length, 20.0F));

    scroll.set_offset({300.0F, 150.0F});
    horizontal = scroll.horizontal_thumb(100.0F, 20.0F);
    assert(horizontal && near(horizontal->position, 75.0F));
    scroll.set_content_size({100.0F, 50.0F});
    assert(!scroll.horizontal_thumb(100.0F, 20.0F));
    assert(near(scroll.horizontal_visible_fraction(), 1.0F));
    assert(!scroll.vertical_thumb(0.0F, 10.0F));
}

} // namespace

int main() {
    bounds_and_clipping();
    coordinate_transforms();
    ensure_visible_and_resize();
    fractions_and_thumbs();
}
