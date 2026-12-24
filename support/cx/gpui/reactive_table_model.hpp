#pragma once

#include <algorithm>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "binding.hpp"
#include "data_table_element.hpp"

namespace cx::gpui {

// UI-thread only, like State and DataTableState. The source State must remain
// alive while it is used by the caller. The adapter may outlive the source.
//
// Project must return rows with unique stable IDs. Assign IDs from the owning
// model, keeping them unchanged across edits, sorting and insertion.
// Edit receives the stable ID, column index and proposed text. It validates and
// updates the owning State (for example with State::update). Return an error
// for rejected edits. Accepted changes appear through the State subscription.
//
// Caller integration:
//   ReactiveTableModel<MyState> table(state, columns, project_rows, apply_edit);
//   DataTableElement element("items", table.table_state());
// Render element with the normal view. In a cell editor's commit handler call
// table.commit_edit(row_id, column_index, text) and display any returned error.
// DataTableElement provides selection and sorting. Its cell_content hook can
// host a caller-owned editor; the default cells are read-only. Keep the adapter
// alive for as long as live updates and edit commits are required. A ModelBinding
// on the same State can load values normally and will trigger the subscription.
class ReactiveTableRows {
public:
    using EditResult = std::expected<void, std::string>;
    using Edit = std::function<EditResult(std::uint64_t, std::size_t, std::string_view)>;

    ReactiveTableRows(std::vector<DataTableColumn> columns,
                      std::vector<DataTableRow> rows, Edit edit,
                      float row_height, float viewport_height, std::size_t overscan);
    [[nodiscard]] std::shared_ptr<DataTableState> table_state() const noexcept;
    [[nodiscard]] bool replace_rows(std::vector<DataTableRow> rows);
    [[nodiscard]] EditResult commit_edit(std::uint64_t id, std::size_t column,
                                         std::string_view text) const;
private:
    std::shared_ptr<DataTableState> table_;
    Edit edit_;
};

template<class T>
class ReactiveTableModel {
public:
    using Project = std::function<std::vector<DataTableRow>(const T&)>;
    using Edit = ReactiveTableRows::Edit;
    using EditResult = ReactiveTableRows::EditResult;

    ReactiveTableModel(State<T>& source, std::vector<DataTableColumn> columns,
                       Project project, Edit edit = {}, float row_height = 24.0F,
                       float viewport_height = 240.0F, std::size_t overscan = 1) {
        if (!project) throw std::invalid_argument("reactive table requires a row projection");
        rows_ = std::make_shared<ReactiveTableRows>(
            std::move(columns), project(source.get()), std::move(edit),
            row_height, viewport_height, overscan);
        const std::weak_ptr<ReactiveTableRows> weak = rows_;
        subscription_ = source.subscribe([weak, project = std::move(project)](const T& value) {
            if (auto rows = weak.lock()) {
                // A rejected projection leaves the previous table intact.
                if (!rows->replace_rows(project(value)))
                    throw std::invalid_argument("reactive table row IDs must be unique");
            }
        });
    }

    ReactiveTableModel(const ReactiveTableModel&) = delete;
    ReactiveTableModel& operator=(const ReactiveTableModel&) = delete;
    ReactiveTableModel(ReactiveTableModel&&) = delete;
    ReactiveTableModel& operator=(ReactiveTableModel&&) = delete;
    ~ReactiveTableModel() { disconnect(); }

    // Disconnect freezes the last table snapshot. Existing elements can still
    // select and sort it. Edits are disabled after disconnect.
    void disconnect() noexcept {
        subscription_.reset();
        rows_.reset();
    }
    [[nodiscard]] bool connected() const noexcept { return static_cast<bool>(subscription_); }
    [[nodiscard]] std::shared_ptr<DataTableState> table_state() const noexcept {
        return rows_ ? rows_->table_state() : nullptr;
    }
    [[nodiscard]] EditResult commit_edit(std::uint64_t id, std::size_t column,
                                         std::string_view text) const {
        const auto rows = rows_;
        if (!rows) return std::unexpected("reactive table is disconnected");
        return rows->commit_edit(id, column, text);
    }
private:
    std::shared_ptr<ReactiveTableRows> rows_;
    Subscription subscription_;
};

} // namespace cx::gpui
