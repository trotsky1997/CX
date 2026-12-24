#include "document_tabs_state.hpp"

#include <algorithm>
#include <utility>

namespace cx::gpui {

DocumentTabsState::DocumentTabsState(DocumentWorkspace& workspace)
    : workspace_(workspace) {
    sync(workspace_.state().get());
    subscription_ = workspace_.subscribe([this](const DocumentWorkspaceSnapshot& value) {
        sync(value);
    });
}

void DocumentTabsState::sync(const DocumentWorkspaceSnapshot& workspace_snapshot) {
    DocumentTabsSnapshot next;
    next.active = workspace_snapshot.active;
    next.revision = workspace_snapshot.revision;
    next.close_confirmation = snapshot_.close_confirmation;

    next.tabs.reserve(workspace_snapshot.documents.size());
    for (const auto& document : workspace_snapshot.documents) {
        auto title = document.title;
        if (document.dirty) title += "*";
        next.tabs.push_back({document.id, std::move(title), document.dirty});
    }

    if (next.close_confirmation &&
        std::none_of(next.tabs.begin(), next.tabs.end(), [&](const DocumentTab& tab) {
            return tab.id == *next.close_confirmation;
        })) {
        next.close_confirmation.reset();
    }
    snapshot_ = std::move(next);
}

std::expected<void, WorkspaceError> DocumentTabsState::select(DocumentId id) {
    return workspace_.select(id);
}

std::expected<void, WorkspaceError>
DocumentTabsState::move_before(DocumentId id, std::optional<DocumentId> anchor) {
    return workspace_.move_before(id, anchor);
}

std::expected<void, WorkspaceError> DocumentTabsState::rename(DocumentId id, std::string new_title) {
    return workspace_.rename(id, std::move(new_title));
}

std::expected<void, WorkspaceError> DocumentTabsState::reopen(DocumentId id) {
    return workspace_.reopen(id);
}

DocumentTabCloseResult DocumentTabsState::request_close(DocumentId id) {
    if (!workspace_.is_open(id)) return DocumentTabCloseResult::failed;

    const auto result = workspace_.close(id, DocumentCloseDecision::require_clean);
    if (result) return DocumentTabCloseResult::closed;
    if (result.error() != WorkspaceError::unsaved_changes)
        return DocumentTabCloseResult::failed;

    snapshot_.close_confirmation = id;
    return DocumentTabCloseResult::confirmation_required;
}

DocumentTabCloseResult DocumentTabsState::confirm_close(DocumentCloseDecision decision) {
    if (!snapshot_.close_confirmation) return DocumentTabCloseResult::failed;
    const auto id = *snapshot_.close_confirmation;
    snapshot_.close_confirmation.reset();

    if (decision == DocumentCloseDecision::cancel)
        return DocumentTabCloseResult::cancelled;
    if (decision != DocumentCloseDecision::discard)
        return DocumentTabCloseResult::failed;

    const auto result = workspace_.close(id, DocumentCloseDecision::discard);
    return result ? DocumentTabCloseResult::closed : DocumentTabCloseResult::failed;
}

} // namespace cx::gpui
