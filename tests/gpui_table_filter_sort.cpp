#include "cx/gpui/table_filter_sort.hpp"

#include <cassert>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <vector>

using namespace cx::gpui;

namespace {

std::vector<DataTableColumn> columns() {
    return {{"Name", 100}, {"Value", 80}};
}

std::vector<DataTableRow> rows() {
    return {{9, {"Beta", "10"}}, {2, {"alpha", "2"}},
            {7, {"ALPHA", "2"}}, {4, {"Other", "bad"}}};
}

void expect_ids(const TableFilterSortModel& model, std::initializer_list<std::uint64_t> expected) {
    const auto& actual = model.table_state()->model().rows();
    assert(actual.size() == expected.size());
    std::size_t index = 0;
    for (const auto id : expected) {
        assert(actual[index].id == id);
        assert(model.view_index(id) == index);
        ++index;
    }
}

void stable_sort_and_types() {
    TableFilterSortModel model(columns(), rows(), 5);
    assert(model.set_sort(TableProjectionSort{1, TableComparison::integer, true}));
    expect_ids(model, {2, 7, 9, 4});
    assert(model.set_sort(TableProjectionSort{1, TableComparison::integer, false}));
    expect_ids(model, {9, 2, 7, 4});
    assert(model.set_sort(TableProjectionSort{0, TableComparison::text, true, false}));
    expect_ids(model, {2, 7, 9, 4});
    assert(model.source_rows()[0].id == 9);
    assert(model.set_sort(std::nullopt));
    expect_ids(model, {9, 2, 7, 4});
    assert(!model.set_sort(TableProjectionSort{2}));
    expect_ids(model, {9, 2, 7, 4});
}

void real_and_text_filters() {
    TableFilterSortModel model(columns(), {{1, {"Apple", "1.25"}},
        {2, {"apricot", "0.5"}}, {3, {"Pear", "nan"}}, {4, {"Apple", "1.25"}}});
    assert(model.set_sort(TableProjectionSort{1, TableComparison::real}));
    expect_ids(model, {2, 1, 4, 3});
    assert(model.set_filter(TableProjectionFilter{0, "ap", TableTextMatch::starts_with, false}));
    expect_ids(model, {2, 1, 4});
    assert(model.set_filter(TableProjectionFilter{std::nullopt, "Apple", TableTextMatch::equals, true}));
    expect_ids(model, {1, 4});
    assert(!model.set_filter(TableProjectionFilter{9, "x"}));
    expect_ids(model, {1, 4});
    assert(model.set_filter(std::nullopt));
    expect_ids(model, {2, 1, 4, 3});
}

void replacement_and_selection() {
    TableFilterSortModel model(columns(), rows(), 10);
    assert(model.select(7));
    assert(model.set_filter(TableProjectionFilter{0, "Beta", TableTextMatch::equals}));
    expect_ids(model, {9});
    assert(model.selected_id() == 7);
    assert(!model.table_state()->model().selected_id());
    assert(!model.replace_rows({{7, {"stale"}}}, 10));
    assert(!model.replace_rows({{7, {}}, {7, {}}}, 11));
    assert(model.version() == 10);
    expect_ids(model, {9});
    assert(model.replace_rows({{7, {"Beta", "3"}}, {9, {"Beta", "8"}}}, 11));
    assert(model.selected_id() == 7);
    assert(model.table_state()->model().selected_id() == 7);
    assert(model.set_sort(TableProjectionSort{1, TableComparison::integer, false}));
    expect_ids(model, {9, 7});
    assert(model.selected_id() == 7);
    assert(model.table_state()->select(9));
    assert(model.set_filter(std::nullopt));
    assert(model.selected_id() == 9);
    assert(model.replace_rows({{7, {"Beta", "3"}}}, 12));
    assert(!model.selected_id());
    assert(!model.select(9));
    assert(model.select(7));
    assert(model.select(std::nullopt));
    assert(!model.selected_id());
}

void duplicate_initial_ids() {
    bool rejected = false;
    try {
        TableFilterSortModel model(columns(), {{1, {}}, {1, {}}});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);
}

} // namespace

int main() {
    stable_sort_and_types();
    real_and_text_filters();
    replacement_and_selection();
    duplicate_initial_ids();
}
