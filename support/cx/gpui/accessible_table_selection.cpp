#include "accessible_table_selection.hpp"

#include <utility>

namespace cx::gpui {

namespace {

std::optional<std::size_t> find_row(const std::vector<DataTableRow>& rows,
                                    std::uint64_t id) noexcept {
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (rows[i].id == id) return i;
    return std::nullopt;
}

} // namespace

AccessibleTableSelection::AccessibleTableSelection(const TableFilterSortModel& model)
    : columns_(model.table_state()->model().columns()), source_(model.source_rows()),
      visible_(model.table_state()->model().rows()), sort_(model.sort()),
      filter_(model.filter()), selected_(model.selected_id()) {
    // Source rows may have a different cell count from the normalized table.
    for (auto& row : source_) row.cells.resize(columns_.size());
}

const std::vector<DataTableColumn>& AccessibleTableSelection::columns() const noexcept {
    return columns_;
}

const std::vector<DataTableRow>& AccessibleTableSelection::source_rows() const noexcept {
    return source_;
}

const std::vector<DataTableRow>& AccessibleTableSelection::visible_rows() const noexcept {
    return visible_;
}

const std::optional<TableProjectionSort>& AccessibleTableSelection::sort() const noexcept {
    return sort_;
}

const std::optional<TableProjectionFilter>& AccessibleTableSelection::filter() const noexcept {
    return filter_;
}

std::optional<std::uint64_t> AccessibleTableSelection::selected_id() const noexcept {
    return selected_;
}

std::optional<std::size_t> AccessibleTableSelection::source_index(std::uint64_t id) const noexcept {
    return find_row(source_, id);
}

std::optional<std::size_t> AccessibleTableSelection::view_index(std::uint64_t id) const noexcept {
    return find_row(visible_, id);
}

std::optional<std::size_t> AccessibleTableSelection::selected_view_index() const noexcept {
    return selected_ ? view_index(*selected_) : std::nullopt;
}

bool AccessibleTableSelection::selection_hidden() const noexcept {
    return selected_ && source_index(*selected_).has_value() && !view_index(*selected_);
}

std::optional<std::string> AccessibleTableSelection::cell_text(
    std::uint64_t id, std::size_t column) const {
    if (column >= columns_.size()) return std::nullopt;
    const auto index = source_index(id);
    if (!index) return std::nullopt;
    return source_[*index].cells[column];
}

std::optional<std::string> AccessibleTableSelection::selected_cell_text(std::size_t column) const {
    return selected_ ? cell_text(*selected_, column) : std::nullopt;
}

std::optional<ElementAccessibilityMetadata> AccessibleTableSelection::header_metadata(
    std::size_t column, std::uint64_t accessibility_id) const {
    if (!accessibility_id || column >= columns_.size()) return std::nullopt;
    ElementAccessibilityMetadata info;
    info.id = accessibility_id;
    info.role = AccessibilityRole::ColumnHeader;
    info.label = columns_[column].title;
    if (sort_ && sort_->column == column)
        info.value = sort_->ascending ? "Ascending" : "Descending";
    return info;
}

std::optional<ElementAccessibilityMetadata> AccessibleTableSelection::row_metadata(
    std::uint64_t row_id, std::uint64_t accessibility_id) const {
    if (!accessibility_id || !view_index(row_id)) return std::nullopt;
    const auto index = source_index(row_id);
    if (!index) return std::nullopt;
    ElementAccessibilityMetadata info;
    info.id = accessibility_id;
    info.role = AccessibilityRole::Row;
    const auto& cells = source_[*index].cells;
    if (!cells.empty()) info.label = cells.front();
    info.selected = selected_ == row_id;
    return info;
}

std::optional<ElementAccessibilityMetadata> AccessibleTableSelection::cell_metadata(
    std::uint64_t row_id, std::size_t column, std::uint64_t accessibility_id) const {
    if (!accessibility_id || !view_index(row_id)) return std::nullopt;
    const auto text = cell_text(row_id, column);
    if (!text) return std::nullopt;
    ElementAccessibilityMetadata info;
    info.id = accessibility_id;
    info.role = AccessibilityRole::Cell;
    info.label = *text;
    info.value = *text;
    info.selected = selected_ == row_id;
    return info;
}

} // namespace cx::gpui
