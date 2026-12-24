#include "../support/cx/gpui/accessible_table_selection.hpp"

#include <cassert>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

using namespace cx::gpui;

namespace {

std::vector<DataTableColumn> columns() {
    return {{"Name", 100}, {"Count", 80}};
}

std::vector<DataTableRow> rows() {
    return {{41, {"Pear", "12"}}, {7, {"Apple", "3"}}, {90, {"Plum"}}};
}

void selection_and_filter() {
    TableFilterSortModel model(columns(), rows());
    const bool selected = model.select(41);
    assert(selected);
    const AccessibleTableSelection before(model);
    assert(before.selected_id() == 41);
    assert(before.selected_view_index() == 0);
    assert(before.selected_cell_text(1) == "12");
    assert(!before.selected_cell_text(2));
    assert(before.cell_text(90, 1) == "");
    assert(!before.cell_text(999, 0));

    TableProjectionFilter filter;
    filter.column = 0;
    filter.text = "Apple";
    filter.match = TableTextMatch::equals;
    const bool filtered = model.set_filter(filter);
    assert(filtered);
    const AccessibleTableSelection hidden(model);
    assert(hidden.filter() && hidden.filter()->text == "Apple");
    assert(hidden.source_rows().size() == 3);
    assert(hidden.visible_rows().size() == 1);
    assert(hidden.visible_rows()[0].id == 7);
    assert(hidden.selected_id() == 41);
    assert(hidden.selection_hidden());
    assert(!hidden.selected_view_index());
    assert(hidden.selected_cell_text(0) == "Pear");
    assert(!hidden.row_metadata(41, 100));
    assert(!hidden.cell_metadata(41, 0, 101));
    assert(hidden.row_metadata(7, 102));
    assert(before.visible_rows().size() == 3);
    assert(!before.selection_hidden());

    const bool cleared = model.set_filter(std::nullopt);
    assert(cleared);
    const AccessibleTableSelection restored(model);
    assert(!restored.selection_hidden());
    assert(restored.selected_view_index() == 0);
    const auto cell = restored.cell_metadata(41, 1, 103);
    assert(cell && cell->role == AccessibilityRole::Cell && cell->selected);
    assert(cell->label == "12" && cell->value == "12");
    assert(!restored.cell_metadata(41, 2, 103));
    assert(!restored.row_metadata(41, 0));
}

void sorting_and_identity() {
    TableFilterSortModel model(columns(), rows());
    const bool selected = model.select(7);
    assert(selected);
    TableProjectionSort sort;
    sort.column = 1;
    sort.comparison = TableComparison::integer;
    sort.ascending = false;
    const bool sorted = model.set_sort(sort);
    assert(sorted);
    const AccessibleTableSelection snapshot(model);
    assert(snapshot.sort() && snapshot.sort()->column == 1);
    assert(snapshot.source_index(7) == 1);
    assert(snapshot.view_index(7) == 1);
    assert(snapshot.visible_rows()[0].id == 41);
    assert(snapshot.visible_rows()[2].id == 90);
    assert(snapshot.selected_view_index() == 1);
    const auto header = snapshot.header_metadata(1, 200);
    assert(header && header->role == AccessibilityRole::ColumnHeader);
    assert(header->value == "Descending");
    const auto other = snapshot.header_metadata(0, 201);
    assert(other && other->value.empty());
    assert(!snapshot.header_metadata(2, 202));
    assert(!snapshot.header_metadata(0, 0));
    const auto row = snapshot.row_metadata(7, 203);
    assert(row && row->role == AccessibilityRole::Row && row->selected);
    assert(row->label == "Apple");
}

void selection_removed_with_source() {
    TableFilterSortModel model(columns(), rows());
    const bool selected = model.select(41);
    assert(selected);
    const bool replaced = model.replace_rows({{7, {"Apple", "3"}}}, 1);
    assert(replaced);
    const AccessibleTableSelection snapshot(model);
    assert(!snapshot.selected_id());
    assert(!snapshot.selection_hidden());
    assert(!snapshot.selected_cell_text(0));
    assert(!snapshot.source_index(41));
}

} // namespace

int main() {
    selection_and_filter();
    sorting_and_identity();
    selection_removed_with_source();
}
