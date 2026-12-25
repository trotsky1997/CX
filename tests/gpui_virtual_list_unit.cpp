#include "../support/cx/gpui/virtual_list.hpp"

#include <cassert>
#include <cmath>
#include <cstddef>
#include <limits>

int main() {
    using cx::gpui::VirtualListModel;

    VirtualListModel list(100, 10.0F, 25.0F, 1);
    assert(list.content_height() == 1000.0F);
    assert(list.visible_range().first == 0);
    assert(list.visible_range().last == 4); // visible rows 0-2 plus one overscan row

    list.set_scroll_offset(25.0F);
    const auto middle = list.visible_range();
    assert(middle.first == 1);
    assert(middle.last == 6);
    assert(list.row_top(3) == 30.0F);
    assert(list.row_bottom(3) == 40.0F);
    list.set_scroll_offset(35.0F);
    assert(list.row_top(3) == 30.0F); // geometry is independent of scrolling

    assert(list.ensure_visible(0) == 0.0F);
    assert(list.ensure_visible(10) == 85.0F);
    std::size_t selected = 10;
    assert(list.move_selection(selected, 1));
    assert(selected == 11);
    assert(list.scroll_offset() == 95.0F);
    assert(list.move_selection(selected, -50));
    assert(selected == 0);
    assert(list.scroll_offset() == 0.0F);
    assert(list.move_selection(selected, 500));
    assert(selected == 99);
    assert(list.scroll_offset() == list.max_scroll_offset());

    list.set_scroll_offset(std::numeric_limits<float>::infinity());
    assert(list.scroll_offset() == 0.0F);
    list.set_scroll_offset(1.0e30F);
    assert(list.scroll_offset() == list.max_scroll_offset());
    list.set_viewport_height(0.0F);
    assert(list.visible_range().first == 0);
    assert(list.visible_range().last == 0); // a zero-height viewport has no visible rows

    VirtualListModel empty(0, 12.0F, 40.0F, 2);
    std::size_t none = 0;
    assert(empty.visible_range().first == 0);
    assert(empty.visible_range().last == 0);
    assert(!empty.move_selection(none, 1));

    VirtualListModel zero_rows(5, -3.0F, 20.0F);
    assert(zero_rows.row_height() == 0.0F);
    assert(zero_rows.content_height() == 0.0F);
    assert(zero_rows.visible_range().last == 0);
    assert(zero_rows.row_top(2) == 0.0F);

    VirtualListModel invalid(3, std::numeric_limits<float>::quiet_NaN(),
                             std::numeric_limits<float>::infinity());
    assert(invalid.row_height() == 0.0F);
    assert(invalid.viewport_height() == 0.0F);
    invalid.set_item_count(0);
    assert(invalid.item_count() == 0);

    VirtualListModel pages(10, 10.0F, 25.0F, 4);
    selected = 0;
    assert(pages.page_selection(selected, true));
    assert(selected == 2);
    assert(pages.scroll_offset() == 5.0F);
    assert(pages.page_selection(selected, true));
    assert(selected == 4);
    assert(pages.scroll_offset() == 25.0F);
    assert(pages.page_selection(selected, false));
    assert(selected == 2);
    assert(pages.scroll_offset() == 20.0F);
    assert(pages.page_selection(selected, false));
    assert(selected == 0);
    assert(pages.scroll_offset() == 0.0F);
    assert(pages.page_selection(selected, false));
    assert(selected == 0);

    selected = 8;
    assert(pages.page_selection(selected, true));
    assert(selected == 9);
    assert(pages.scroll_offset() == pages.max_scroll_offset());
    assert(pages.page_selection(selected, true));
    assert(selected == 9);
    selected = std::numeric_limits<std::size_t>::max();
    assert(pages.page_selection(selected, false));
    assert(selected == 7);
    assert(pages.row_top(selected) >= pages.scroll_offset());
    assert(pages.row_bottom(selected) <= pages.scroll_offset() + pages.viewport_height());

    pages.set_viewport_height(5.0F);
    selected = 3;
    assert(pages.page_selection(selected, true));
    assert(selected == 4);
    assert(pages.page_selection(selected, false));
    assert(selected == 3);

    VirtualListModel tall(10, 10.0F, 4.0F);
    assert(tall.ensure_visible(3) == 30.0F);
    assert(tall.ensure_visible(3) == 30.0F);
    tall.set_scroll_offset(34.0F);
    assert(tall.ensure_visible(3) == 30.0F);
    tall.set_scroll_offset(75.0F);
    assert(tall.ensure_visible(3) == 30.0F);
    assert(tall.ensure_visible(9) == 90.0F);
    assert(tall.ensure_visible(9) == 90.0F);
    selected = 9;
    assert(tall.move_selection(selected, 0));
    assert(selected == 9 && tall.scroll_offset() == 90.0F);

    tall.set_viewport_height(12.0F);
    tall.set_scroll_offset(21.0F);
    assert(tall.ensure_visible(3) == 28.0F);
    assert(tall.ensure_visible(3) == 28.0F);
    tall.set_scroll_offset(29.0F);
    assert(tall.ensure_visible(3) == 29.0F);

    selected = 42;
    assert(!empty.page_selection(selected, true));
    assert(selected == 42);
    assert(empty.scroll_offset() == 0.0F);
    assert(!zero_rows.page_selection(selected, false));
    assert(selected == 42);
    assert(zero_rows.scroll_offset() == 0.0F);
    pages.set_viewport_height(0.0F);
    const float offset = pages.scroll_offset();
    assert(!pages.page_selection(selected, true));
    assert(selected == 42);
    assert(pages.scroll_offset() == offset);
}
