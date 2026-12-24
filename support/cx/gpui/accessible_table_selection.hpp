#pragma once

#include "table_filter_sort.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cx::gpui {

// An owning UI-thread snapshot. View indices refer to the filtered, sorted
// table order, including rows outside the current viewport.
class AccessibleTableSelection {
public:
    explicit AccessibleTableSelection(const TableFilterSortModel& model);

    [[nodiscard]] const std::vector<DataTableColumn>& columns() const noexcept;
    [[nodiscard]] const std::vector<DataTableRow>& source_rows() const noexcept;
    [[nodiscard]] const std::vector<DataTableRow>& visible_rows() const noexcept;
    [[nodiscard]] const std::optional<TableProjectionSort>& sort() const noexcept;
    [[nodiscard]] const std::optional<TableProjectionFilter>& filter() const noexcept;
    [[nodiscard]] std::optional<std::uint64_t> selected_id() const noexcept;
    [[nodiscard]] std::optional<std::size_t> source_index(std::uint64_t id) const noexcept;
    [[nodiscard]] std::optional<std::size_t> view_index(std::uint64_t id) const noexcept;
    [[nodiscard]] std::optional<std::size_t> selected_view_index() const noexcept;
    [[nodiscard]] bool selection_hidden() const noexcept;

    // Column identity is the column index used by DataTableState. A hidden
    // selection still exposes its source cell. Invalid columns have no value.
    [[nodiscard]] std::optional<std::string> selected_cell_text(std::size_t column) const;
    [[nodiscard]] std::optional<std::string> cell_text(std::uint64_t id, std::size_t column) const;

    // The caller supplies stable application-assigned accessibility IDs.
    // Metadata can be returned from build_element_accessibility's lookup.
    [[nodiscard]] std::optional<ElementAccessibilityMetadata> header_metadata(
        std::size_t column, std::uint64_t accessibility_id) const;
    [[nodiscard]] std::optional<ElementAccessibilityMetadata> row_metadata(
        std::uint64_t row_id, std::uint64_t accessibility_id) const;
    [[nodiscard]] std::optional<ElementAccessibilityMetadata> cell_metadata(
        std::uint64_t row_id, std::size_t column, std::uint64_t accessibility_id) const;

private:
    std::vector<DataTableColumn> columns_;
    std::vector<DataTableRow> source_;
    std::vector<DataTableRow> visible_;
    std::optional<TableProjectionSort> sort_;
    std::optional<TableProjectionFilter> filter_;
    std::optional<std::uint64_t> selected_;
};

} // namespace cx::gpui
