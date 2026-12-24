#pragma once

#include "workspace_document_search.hpp"

#include <cstddef>
#include <optional>

namespace cx::gpui {

// Navigates a snapshot of workspace search results. The workspace must outlive
// the navigator. Matches are checked against the live workspace before use.
class DocumentSearchNavigation {
public:
    explicit DocumentSearchNavigation(const DocumentWorkspace& workspace) noexcept;
    DocumentSearchNavigation(const DocumentWorkspace& workspace, WorkspaceSearchResult result);

    // Replacing results clears the active match, even when the query is unchanged.
    void set_results(WorkspaceSearchResult result);
    void clear() noexcept;
    void clear_selection() noexcept;

    [[nodiscard]] const WorkspaceSearchResult& results() const noexcept { return results_; }
    [[nodiscard]] std::optional<std::size_t> active_index() const;
    [[nodiscard]] std::optional<WorkspaceSearchMatch> active_match() const;

    // Select by flat result index or by document ID and zero-based occurrence
    // within that document. Failed selections leave the cursor unchanged.
    [[nodiscard]] std::optional<WorkspaceSearchMatch> select_match(std::size_t index);
    [[nodiscard]] std::optional<WorkspaceSearchMatch>
    select_document(DocumentId id, std::size_t occurrence = 0);

    // Navigation follows flat_matches order, wraps, and skips stale matches.
    // With no cursor, next starts at the beginning and previous at the end.
    [[nodiscard]] std::optional<WorkspaceSearchMatch> next();
    [[nodiscard]] std::optional<WorkspaceSearchMatch> previous();

private:
    [[nodiscard]] bool fresh(std::size_t index) const;
    [[nodiscard]] std::optional<WorkspaceSearchMatch> step(bool forward);

    const DocumentWorkspace& workspace_;
    WorkspaceSearchResult results_{};
    // Retain the position of an invalidated match so navigation can continue
    // from that position without exposing it as an active match.
    std::optional<std::size_t> cursor_;
};

} // namespace cx::gpui
