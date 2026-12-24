#pragma once

#include "document_workspace.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::gpui {

inline constexpr std::size_t kDefaultWorkspaceSearchMaxMatches = 4096;
inline constexpr std::size_t kHardWorkspaceSearchMaxMatches = 65536;
inline constexpr std::size_t kDefaultWorkspaceSearchMaxMatchesPerDocument = 1024;
inline constexpr std::size_t kDefaultWorkspaceSearchMaxQueryBytes = 256;
inline constexpr std::size_t kHardWorkspaceSearchMaxQueryBytes = 4096;
inline constexpr std::size_t kDefaultWorkspaceSearchMaxDocuments = 256;
inline constexpr std::size_t kHardWorkspaceSearchMaxDocuments = 4096;
inline constexpr std::size_t kDefaultWorkspaceSearchMaxBytesScanned = 16U << 20;

enum class WorkspaceSearchError {
    invalid_query_utf8,
    query_too_large,
    invalid_limits,
    no_selection,
    selection_out_of_range,
    stale_selection,
    workspace_mismatch
};

enum class WorkspaceSearchScope {
    all_open,
    active_only
};

enum class WorkspaceSearchOrder {
    tab_order,
    active_first
};

struct WorkspaceSearchOptions {
    bool match_case{true};
    WorkspaceSearchScope scope{WorkspaceSearchScope::all_open};
    WorkspaceSearchOrder order{WorkspaceSearchOrder::tab_order};
    std::size_t max_total_matches{kDefaultWorkspaceSearchMaxMatches};
    std::size_t max_matches_per_document{kDefaultWorkspaceSearchMaxMatchesPerDocument};
    std::size_t max_query_bytes{kDefaultWorkspaceSearchMaxQueryBytes};
    std::size_t max_documents{kDefaultWorkspaceSearchMaxDocuments};
    std::size_t max_bytes_scanned{kDefaultWorkspaceSearchMaxBytesScanned};

    [[nodiscard]] bool operator==(const WorkspaceSearchOptions&) const noexcept = default;
};

struct WorkspaceByteRange {
    std::size_t begin{};
    std::size_t end{};

    [[nodiscard]] bool empty() const noexcept { return begin == end; }
    [[nodiscard]] std::size_t size() const noexcept { return end - begin; }
    [[nodiscard]] bool operator==(const WorkspaceByteRange&) const noexcept = default;
};

struct WorkspaceSearchMatch {
    DocumentId document_id{};
    std::uint64_t document_version{};
    WorkspaceByteRange range{};

    [[nodiscard]] bool operator==(const WorkspaceSearchMatch&) const noexcept = default;
};

struct WorkspaceDocumentMatches {
    DocumentId document_id{};
    std::string title;
    std::uint64_t document_version{};
    bool active{};
    bool dirty{};
    bool truncated{};
    std::vector<WorkspaceByteRange> ranges;

    [[nodiscard]] bool operator==(const WorkspaceDocumentMatches&) const noexcept = default;
};

struct WorkspaceSearchResult {
    std::string query;
    WorkspaceSearchOptions options{};
    std::uint64_t workspace_revision{};
    DocumentId active_document{};
    std::size_t documents_scanned{};
    std::size_t bytes_scanned{};
    std::size_t total_matches{};
    bool truncated{};
    std::vector<WorkspaceDocumentMatches> documents;
    std::vector<WorkspaceSearchMatch> flat_matches;

    [[nodiscard]] bool operator==(const WorkspaceSearchResult&) const noexcept = default;
};

enum class SelectionStaleReason {
    none,
    no_selection,
    document_edited,
    document_closed,
    document_missing
};

struct WorkspaceSelectionReport {
    SelectionStaleReason reason{SelectionStaleReason::none};
    std::optional<WorkspaceSearchMatch> selected;
    std::optional<std::uint64_t> current_document_version;
    bool document_open{};
    bool range_in_bounds{};
    bool text_still_matches{};

    [[nodiscard]] bool has_selection() const noexcept { return selected.has_value(); }
    [[nodiscard]] bool is_valid() const noexcept {
        return selected.has_value() && reason == SelectionStaleReason::none;
    }
    [[nodiscard]] bool is_stale() const noexcept {
        return reason == SelectionStaleReason::document_edited ||
               reason == SelectionStaleReason::document_closed ||
               reason == SelectionStaleReason::document_missing;
    }
};

struct WorkspaceSearchRefreshReport {
    bool results_changed{};
    bool selection_became_stale{};
    WorkspaceSelectionReport stale_selection{};
};

struct WorkspaceSearchStepResult {
    std::optional<WorkspaceSearchMatch> match;
    bool refreshed{};
    WorkspaceSelectionReport prior_selection_stale{};
};

// Validates bounded search options against hard limits.
[[nodiscard]] std::expected<void, WorkspaceSearchError>
validate_workspace_search_options(const WorkspaceSearchOptions& options) noexcept;

// Performs a bounded in-memory UTF-8 literal search across open documents in
// caller-owned DocumentWorkspace. Does not touch the filesystem.
[[nodiscard]] std::expected<WorkspaceSearchResult, WorkspaceSearchError>
search_workspace_documents(const DocumentWorkspace& workspace,
                           std::string_view query,
                           const WorkspaceSearchOptions& options = {});

// Checks whether a previously recorded match is still fresh against the live
// DocumentWorkspace (open state, document version, and optional byte slice).
[[nodiscard]] WorkspaceSelectionReport
validate_workspace_selection(const DocumentWorkspace& workspace,
                             std::optional<WorkspaceSearchMatch> selected,
                             std::string_view query = {},
                             bool match_case = true);

// Stateful bounded search controller borrowing a caller-owned DocumentWorkspace.
class WorkspaceDocumentSearch {
public:
    explicit WorkspaceDocumentSearch(const DocumentWorkspace& workspace,
                                     WorkspaceSearchOptions options = {});
    WorkspaceDocumentSearch(const WorkspaceDocumentSearch&) = delete;
    WorkspaceDocumentSearch& operator=(const WorkspaceDocumentSearch&) = delete;
    WorkspaceDocumentSearch(WorkspaceDocumentSearch&&) = delete;
    WorkspaceDocumentSearch& operator=(WorkspaceDocumentSearch&&) = delete;

    [[nodiscard]] const DocumentWorkspace& workspace() const noexcept { return workspace_; }
    [[nodiscard]] const std::string& query() const noexcept { return query_; }
    [[nodiscard]] const WorkspaceSearchOptions& options() const noexcept { return options_; }
    [[nodiscard]] const WorkspaceSearchResult& result() const noexcept { return result_; }
    [[nodiscard]] const std::vector<WorkspaceSearchMatch>& matches() const noexcept {
        return result_.flat_matches;
    }
    [[nodiscard]] const std::vector<WorkspaceDocumentMatches>& documents() const noexcept {
        return result_.documents;
    }
    [[nodiscard]] std::optional<std::size_t> selected_index() const noexcept { return selected_index_; }
    [[nodiscard]] std::optional<WorkspaceSearchMatch> selected_match() const noexcept;
    [[nodiscard]] bool truncated() const noexcept { return result_.truncated; }
    [[nodiscard]] const std::optional<WorkspaceSelectionReport>&
    last_stale_report() const noexcept {
        return last_stale_report_;
    }

    // Sets query (must be valid UTF-8 and <= max_query_bytes) and executes bounded search.
    [[nodiscard]] std::expected<void, WorkspaceSearchError> set_query(std::string_view query);

    // Updates search options and re-runs the search if query is non-empty.
    [[nodiscard]] std::expected<void, WorkspaceSearchError>
    set_options(const WorkspaceSearchOptions& options);

    // Re-runs bounded search against the current workspace. Reports and clears any
    // selected match that became stale due to document edit or close.
    [[nodiscard]] WorkspaceSearchRefreshReport refresh();

    // Selects a match by flat index in matches().
    [[nodiscard]] std::expected<WorkspaceSearchMatch, WorkspaceSearchError>
    select_match(std::size_t flat_index);

    void clear_selection() noexcept;

    // Evaluates the currently selected match against the live DocumentWorkspace.
    [[nodiscard]] WorkspaceSelectionReport selection_report() const;

    // Returns true if workspace revision or any open document version changed since last search.
    [[nodiscard]] bool is_workspace_stale() const;

    // Steps to the next or previous match across open tabs, refreshing first if needed.
    [[nodiscard]] WorkspaceSearchStepResult step(bool reverse = false, bool wrap = true);

    // Activates the selected match's tab in the caller-owned workspace only if fresh.
    [[nodiscard]] std::expected<WorkspaceSearchMatch, WorkspaceSearchError>
    activate_selected(DocumentWorkspace& workspace) const;

private:
    const DocumentWorkspace& workspace_;
    WorkspaceSearchOptions options_{};
    std::string query_;
    WorkspaceSearchResult result_{};
    std::optional<std::size_t> selected_index_;
    mutable std::optional<WorkspaceSelectionReport> last_stale_report_;
};

} // namespace cx::gpui
