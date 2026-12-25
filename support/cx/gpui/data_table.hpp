#pragma once

#include "virtual_list.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::gpui {

struct DataTableColumn {
    std::string title;
    float width{};
    float min_width{};
    float max_width{VirtualListModel::max_dimension};
};

struct DataTableRow {
    std::uint64_t id{};
    std::vector<std::string> cells;
};

struct DataTableRowRange {
    std::size_t first{};
    std::size_t last{}; // Half-open range in the current sorted row order.
};

// The same value is a model sort key and a typed table action.
struct DataTableSort {
    static constexpr std::string_view action_name="gpui.table.sort";
    std::size_t column{};
    bool ascending{true};
};

// Owning table model. Input row cells are resized to the column count; missing
// cells become empty and excess cells are discarded. Row ids must be unique.
class DataTableModel {
public:
    explicit DataTableModel(std::vector<DataTableColumn> columns = {},
                            std::vector<DataTableRow> rows = {},
                            float row_height = 24.0F,
                            float viewport_height = 0.0F,
                            std::size_t overscan = 0)
        : columns_(std::move(columns)), rows_(std::move(rows)),
          list_(0, row_height, viewport_height, overscan) {
        normalize_columns();
        if (!normalize_rows()) throw std::invalid_argument("data table row IDs must be unique");
        list_.set_item_count(rows_.size());
    }

    [[nodiscard]] const std::vector<DataTableColumn>& columns() const noexcept { return columns_; }
    [[nodiscard]] const std::vector<DataTableRow>& rows() const noexcept { return rows_; }
    [[nodiscard]] float total_width() const noexcept {
        float total = 0.0F;
        for (const auto& column : columns_) total += column.width;
        return total;
    }
    [[nodiscard]] std::optional<std::uint64_t> selected_id() const noexcept { return selected_id_; }

    // Replaces rows while preserving a selection only if its id remains present.
    [[nodiscard]] bool set_rows(std::vector<DataTableRow> rows) {
        rows_ = std::move(rows);
        if (!normalize_rows()) return false;
        list_.set_item_count(rows_.size());
        if (selected_id_ && !find_id(*selected_id_)) selected_id_.reset();
        return true;
    }

    [[nodiscard]] bool select(std::optional<std::uint64_t> id) noexcept {
        if (id && !find_id(*id)) return false;
        selected_id_ = id;
        return true;
    }

    [[nodiscard]] bool sort_by_column(std::size_t column, bool ascending = true) {
        if (column >= columns_.size()) return false;
        std::stable_sort(rows_.begin(), rows_.end(), [column, ascending](const auto& a, const auto& b) {
            if (a.cells[column] == b.cells[column]) return a.id < b.id;
            return ascending ? a.cells[column] < b.cells[column] : a.cells[column] > b.cells[column];
        });
        return true;
    }

    [[nodiscard]] bool sort_by_columns(std::span<const DataTableSort> keys) {
        for (const auto& key : keys)
            if (key.column >= columns_.size()) return false;
        if (keys.empty()) return true;
        std::stable_sort(rows_.begin(), rows_.end(), [keys](const auto& a, const auto& b) {
            for (const auto& key : keys) {
                const auto& left = a.cells[key.column];
                const auto& right = b.cells[key.column];
                if (left != right) return key.ascending ? left < right : left > right;
            }
            return false;
        });
        return true;
    }

    [[nodiscard]] bool resize_column(std::size_t column, float requested_width) noexcept {
        if (column >= columns_.size()) return false;
        columns_[column].width = clamp_width(columns_[column], requested_width);
        return true;
    }

    void set_viewport_height(float height) noexcept { list_.set_viewport_height(height); }
    void set_scroll_offset(float offset) noexcept { list_.set_scroll_offset(offset); }
    [[nodiscard]] float scroll_offset() const noexcept { return list_.scroll_offset(); }
    [[nodiscard]] DataTableRowRange visible_range() const noexcept {
        const auto range = list_.visible_range();
        return {range.first, range.last};
    }
    [[nodiscard]] float row_height() const noexcept { return list_.row_height(); }
    [[nodiscard]] float viewport_height() const noexcept { return list_.viewport_height(); }
    [[nodiscard]] float ensure_visible(std::size_t row) noexcept { return list_.ensure_visible(row); }
    [[nodiscard]] std::optional<std::size_t> selected_index() const noexcept {
        return selected_id_?find_id(*selected_id_):std::nullopt;
    }

private:
    std::vector<DataTableColumn> columns_;
    std::vector<DataTableRow> rows_;
    VirtualListModel list_;
    std::optional<std::uint64_t> selected_id_;

    [[nodiscard]] static float finite_nonnegative(float value) noexcept {
        return std::isfinite(value) ? std::clamp(value, 0.0F, VirtualListModel::max_dimension) : 0.0F;
    }
    [[nodiscard]] static float clamp_width(const DataTableColumn& column, float value) noexcept {
        return std::clamp(finite_nonnegative(value), column.min_width, column.max_width);
    }
    void normalize_columns() noexcept {
        for (auto& column : columns_) {
            column.min_width = finite_nonnegative(column.min_width);
            column.max_width = std::max(column.min_width, finite_nonnegative(column.max_width));
            column.width = clamp_width(column, column.width);
        }
    }
    [[nodiscard]] bool normalize_rows() {
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            for (std::size_t j = 0; j < i; ++j)
                if (rows_[i].id == rows_[j].id) return false;
            rows_[i].cells.resize(columns_.size());
        }
        return true;
    }
    [[nodiscard]] std::optional<std::size_t> find_id(std::uint64_t id) const noexcept {
        for (std::size_t i = 0; i < rows_.size(); ++i)
            if (rows_[i].id == id) return i;
        return std::nullopt;
    }
};

} // namespace cx::gpui
