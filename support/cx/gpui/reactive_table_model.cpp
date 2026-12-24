#include "reactive_table_model.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace cx::gpui {

ReactiveTableRows::ReactiveTableRows(std::vector<DataTableColumn> columns,
                                     std::vector<DataTableRow> rows, Edit edit,
                                     float row_height, float viewport_height,
                                     std::size_t overscan)
    : table_(std::make_shared<DataTableState>(std::move(columns), std::move(rows),
                                               row_height, viewport_height, overscan)),
      edit_(std::move(edit)) {}

std::shared_ptr<DataTableState> ReactiveTableRows::table_state() const noexcept {
    return table_;
}

bool ReactiveTableRows::replace_rows(std::vector<DataTableRow> rows) {
    // DataTableState validates IDs before replacement, restores the sort order
    // and retains selection by ID when that ID is still present.
    return table_->set_rows(std::move(rows));
}

ReactiveTableRows::EditResult ReactiveTableRows::commit_edit(
    std::uint64_t id, std::size_t column, std::string_view text) const {
    const auto& model = table_->model();
    if (column >= model.columns().size()) return std::unexpected("column does not exist");
    const auto& rows = model.rows();
    if (std::none_of(rows.begin(), rows.end(), [id](const auto& row) { return row.id == id; }))
        return std::unexpected("row does not exist");
    if (!edit_) return std::unexpected("table is read-only");
    // The callback may synchronously update the source and replace table rows.
    // Keep both the callable and input text alive through that notification.
    const auto edit = edit_;
    const std::string owned_text(text);
    return edit(id, column, owned_text);
}

} // namespace cx::gpui
