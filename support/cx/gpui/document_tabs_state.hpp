#pragma once

#include "document_workspace.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace cx::gpui {

// UI-facing tab state backed by a DocumentWorkspace. Document IDs are used
// directly as tab IDs, so selection and close requests never replace documents.
struct DocumentTab {
    DocumentId id{};
    std::string title;
    bool dirty{};
};

struct DocumentTabsSnapshot {
    std::vector<DocumentTab> tabs;
    DocumentId active{};
    std::optional<DocumentId> close_confirmation;
    std::uint64_t revision{};
};

enum class DocumentTabCloseResult {
    closed,
    confirmation_required,
    cancelled,
    failed
};

class DocumentTabsState {
public:
    explicit DocumentTabsState(DocumentWorkspace& workspace);
    DocumentTabsState(const DocumentTabsState&) = delete;
    DocumentTabsState& operator=(const DocumentTabsState&) = delete;

    [[nodiscard]] const DocumentTabsSnapshot& snapshot() const noexcept { return snapshot_; }
    [[nodiscard]] DocumentId active() const noexcept { return snapshot_.active; }
    [[nodiscard]] const std::vector<DocumentTab>& tabs() const noexcept { return snapshot_.tabs; }
    [[nodiscard]] std::optional<DocumentId> close_confirmation() const noexcept {
        return snapshot_.close_confirmation;
    }

    [[nodiscard]] std::expected<void, WorkspaceError> select(DocumentId id);
    [[nodiscard]] std::expected<void, WorkspaceError>
    move_before(DocumentId id, std::optional<DocumentId> anchor);
    [[nodiscard]] std::expected<void, WorkspaceError> rename(DocumentId id, std::string new_title);
    [[nodiscard]] std::expected<void, WorkspaceError> reopen(DocumentId id);
    [[nodiscard]] DocumentTabCloseResult request_close(DocumentId id);
    [[nodiscard]] DocumentTabCloseResult confirm_close(DocumentCloseDecision decision);

private:
    void sync(const DocumentWorkspaceSnapshot& workspace_snapshot);

    DocumentWorkspace& workspace_;
    Subscription subscription_;
    DocumentTabsSnapshot snapshot_;
};

} // namespace cx::gpui
