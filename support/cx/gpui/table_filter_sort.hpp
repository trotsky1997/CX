#pragma once

#include "data_table_element.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace cx::gpui {

enum class TableComparison { text, integer, real };
enum class TableTextMatch { contains, equals, starts_with };

struct TableProjectionSort {
    std::size_t column{};
    TableComparison comparison{TableComparison::text};
    bool ascending{true};
    bool case_sensitive{true};
};

struct TableProjectionFilter {
    // An absent column searches every column.
    std::optional<std::size_t> column;
    std::string text;
    TableTextMatch match{TableTextMatch::contains};
    bool case_sensitive{true};
};

// UI-thread-owned projection. Source rows are copied and never reordered by
// view operations. Equal sort keys retain source order. Invalid numeric cells
// sort after valid values in either direction.
class TableFilterSortModel {
public:
    explicit TableFilterSortModel(std::vector<DataTableColumn> columns,
                                  std::vector<DataTableRow> rows = {},
                                  std::uint64_t version = 0,
                                  float row_height = 24.0F,
                                  float viewport_height = 240.0F,
                                  std::size_t overscan = 1);

    TableFilterSortModel(const TableFilterSortModel&) = delete;
    TableFilterSortModel& operator=(const TableFilterSortModel&) = delete;

    // Bind the element to this state. Route sort requests through set_sort
    // so the projection controls comparison semantics. Selection made by the
    // element is read back by selected_id() before each projection change.
    [[nodiscard]] std::shared_ptr<DataTableState> table_state() const noexcept;
    [[nodiscard]] std::uint64_t version() const noexcept;
    [[nodiscard]] const std::vector<DataTableRow>& source_rows() const noexcept;
    [[nodiscard]] std::optional<TableProjectionSort> sort() const;
    [[nodiscard]] std::optional<TableProjectionFilter> filter() const;

    // Reject duplicate IDs and versions no newer than the current version.
    // Rejected operations leave the source and projection unchanged.
    [[nodiscard]] bool replace_rows(std::vector<DataTableRow> rows, std::uint64_t version);
    [[nodiscard]] bool set_sort(std::optional<TableProjectionSort> sort);
    [[nodiscard]] bool set_filter(std::optional<TableProjectionFilter> filter);

    // Selection survives filtering while the ID still exists in the source.
    // Selecting an absent source ID fails. nullopt explicitly clears it.
    [[nodiscard]] std::optional<std::uint64_t> selected_id() const noexcept;
    [[nodiscard]] bool select(std::optional<std::uint64_t> id);
    [[nodiscard]] std::optional<std::size_t> view_index(std::uint64_t id) const noexcept;

private:
    std::vector<DataTableRow> source_;
    std::shared_ptr<DataTableState> table_;
    std::uint64_t version_{};
    std::size_t column_count_{};
    std::optional<TableProjectionSort> sort_;
    std::optional<TableProjectionFilter> filter_;
    std::optional<std::uint64_t> selection_;

    [[nodiscard]] std::vector<DataTableRow> project(const std::vector<DataTableRow>& rows,
        const std::optional<TableProjectionSort>& sort,
        const std::optional<TableProjectionFilter>& filter) const;
    void publish(std::vector<DataTableRow> rows, std::optional<std::uint64_t> selection);
};

} // namespace cx::gpui
