#include "../support/cx/gpui/data_table.hpp"

#include <cassert>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using cx::gpui::DataTableColumn;
using cx::gpui::DataTableModel;
using cx::gpui::DataTableRow;
using cx::gpui::DataTableSort;

int main() {
    DataTableModel table(
        {{"Name", 100.0F, 40.0F, 180.0F}, {"Group", 80.0F, 30.0F, 120.0F}},
        {{3, {"Zed", "B"}}, {1, {"Ada", "A"}}, {2, {"Ada", "A"}},
         {4, {"Mia", "C"}}, {5, {"Bo", "B"}}},
        10.0F, 20.0F, 0);

    assert(table.total_width() == 180.0F);
    assert(table.sort_by_column(0));
    assert(table.rows()[0].id == 1 && table.rows()[1].id == 2);
    assert(table.sort_by_column(0, false));
    assert(table.rows()[0].id == 3);

    assert(table.select(2));
    assert(table.selected_id() == 2);
    assert(!table.select(999));
    assert(table.selected_id() == 2);

    assert(table.resize_column(0, 500.0F));
    assert(table.columns()[0].width == 180.0F);
    assert(table.resize_column(1, -10.0F));
    assert(table.columns()[1].width == 30.0F);
    assert(!table.resize_column(9, 50.0F));
    assert(table.total_width() == 210.0F);

    table.set_scroll_offset(std::numeric_limits<float>::infinity());
    assert(table.scroll_offset() == 0.0F);
    auto range = table.visible_range();
    assert(range.first == 0 && range.last == 2);
    table.set_viewport_height(0.0F);
    range = table.visible_range();
    assert(range.first == 0 && range.last == 0);

    assert(!table.set_rows({{7, {"One"}}, {7, {"Duplicate"}}}));
    assert(table.rows().size() == 2); // Failed replacement leaves the supplied rows owned.
    DataTableModel empty({{"Only", 50.0F, 10.0F, 100.0F}});
    assert(empty.visible_range().first == 0 && empty.visible_range().last == 0);
    assert(!empty.select(1));
    bool duplicate_ids_rejected = false;
    try {
        DataTableModel invalid({{"Only", 50.0F}}, {{1, {"a"}}, {1, {"b"}}});
    } catch (const std::invalid_argument&) {
        duplicate_ids_rejected = true;
    }
    assert(duplicate_ids_rejected);

    DataTableModel multi(
        {{"Name", 100.0F}, {"Group", 80.0F}},
        {{8, {"Ada", "B"}}, {7, {"Bo", "A"}}, {3, {"Ada", "B"}},
         {6, {"Zed", "B"}}, {1, {"Ada", "A"}}});
    const auto assert_order = [&multi](const std::vector<std::uint64_t>& ids) {
        assert(multi.rows().size() == ids.size());
        for (std::size_t i = 0; i < ids.size(); ++i) assert(multi.rows()[i].id == ids[i]);
    };

    const std::vector<DataTableSort> keys{{1, true}, {0, false}};
    assert(multi.sort_by_columns(keys));
    assert_order({7, 1, 6, 8, 3}); // Equal keys retain their original order.
    const std::vector<DataTableSort> reverse_keys{{1, false}, {0, true}};
    assert(multi.sort_by_columns(reverse_keys));
    assert_order({8, 3, 6, 1, 7});

    assert(multi.sort_by_columns({}));
    assert_order({8, 3, 6, 1, 7});
    const std::vector<DataTableSort> invalid_keys{{0, false}, {2, true}};
    assert(!multi.sort_by_columns(invalid_keys));
    assert_order({8, 3, 6, 1, 7});
    return 0;
}
