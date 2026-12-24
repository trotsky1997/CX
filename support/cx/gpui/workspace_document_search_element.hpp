#pragma once

#include "workspace_document_search.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::gpui {

// A result row is identified by its document, version and byte range. Its
// identity remains stable when other results are inserted or reordered.
[[nodiscard]] std::string workspace_search_row_id(std::string_view key,
                                                   const WorkspaceSearchMatch& match);

enum class WorkspaceSearchRowStatus {
    fresh,
    stale,
    unknown
};

struct WorkspaceSearchRow {
    WorkspaceSearchMatch match{};
    std::string title;
    std::string accessibility_label;
    WorkspaceSearchRowStatus status{WorkspaceSearchRowStatus::unknown};
    SelectionStaleReason reason{SelectionStaleReason::none};
    bool selected{};
    bool active{};
    bool dirty{};
};

struct WorkspaceSearchSelectResult {
    static constexpr std::string_view action_name = "gpui.workspace-search.select";
    WorkspaceSearchMatch match{};
};

enum class WorkspaceSearchElementError {
    unknown_result,
    stale_result,
    workspace_mismatch,
    selection_failed
};

// UI-thread model borrowing the caller's search results and workspace. Both
// must outlive the model. Rows are generated from the current result and live
// workspace, so edits and closes are reflected without a separate cache.
class WorkspaceDocumentSearchElement {
public:
    WorkspaceDocumentSearchElement(DocumentWorkspace& workspace,
                                   const WorkspaceSearchResult& result) noexcept;
    WorkspaceDocumentSearchElement(DocumentWorkspace& workspace,
                                   const WorkspaceDocumentSearch& search) noexcept;

    [[nodiscard]] const WorkspaceSearchResult& result() const noexcept { return result_; }
    [[nodiscard]] std::size_t row_count() const noexcept { return result_.flat_matches.size(); }
    [[nodiscard]] std::optional<WorkspaceSearchMatch> selected() const noexcept { return selected_; }
    [[nodiscard]] std::optional<WorkspaceSearchRow> row(std::size_t index) const;
    [[nodiscard]] std::vector<WorkspaceSearchRow> rows() const;
    [[nodiscard]] std::string accessibility_label() const;

    // Resolves the action against the current results and validates the live
    // document before activating it. A failed action leaves selection intact.
    [[nodiscard]] std::expected<WorkspaceSearchMatch, WorkspaceSearchElementError>
    select(const WorkspaceSearchSelectResult& action);
    void clear_selection() noexcept { selected_.reset(); }

private:
    [[nodiscard]] WorkspaceSearchRow make_row(const WorkspaceSearchMatch& match) const;

    DocumentWorkspace& workspace_;
    const WorkspaceSearchResult& result_;
    const DocumentWorkspace* search_workspace_{};
    std::optional<WorkspaceSearchMatch> selected_;
};

} // namespace cx::gpui
