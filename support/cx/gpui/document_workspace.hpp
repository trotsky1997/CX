#pragma once

#include "state.hpp"
#include "text_document_edits.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace cx::gpui {

using DocumentId = std::uint64_t;

enum class WorkspaceError {
    unknown_document,
    not_open,
    already_open,
    close_cancelled,
    unsaved_changes,
    capacity_exceeded,
    id_exhausted,
    invalid_utf8,
    too_large,
    stale_version
};

enum class DocumentCloseDecision {
    require_clean,
    discard,
    cancel
};

struct WorkspaceDocumentInfo {
    DocumentId id{};
    std::string title;
    std::uint64_t version{};
    bool dirty{};
};

// An immutable-by-convention snapshot suitable for tab bars and other UI state.
// Documents appear in their current tab order.
struct DocumentWorkspaceSnapshot {
    std::vector<WorkspaceDocumentInfo> documents;
    DocumentId active{};
    std::uint64_t revision{};
};

struct WorkspaceDocumentEdit {
    DocumentId id{};
    std::uint64_t expected_version{};
    std::vector<SourceEdit> edits;
    DocumentEditOptions options{};
};

struct WorkspaceEditTransactionResult {
    std::vector<std::pair<DocumentId,DocumentEditTransactionResult>> results;
    bool changed{};
};

struct WorkspaceEditTransactionError {
    DocumentId id{};
    DocumentEditError error;
};

// UI-thread-owned workspace. Opening takes an owned copy of caller-provided text.
// Closed documents remain available for reopening under their original IDs.
// No filesystem or platform services are used.
class DocumentWorkspace {
public:
    explicit DocumentWorkspace(std::size_t max_bytes = 1U << 20,
                               std::size_t undo_entries = 128,
                               std::size_t undo_bytes = 8U << 20);
    DocumentWorkspace(const DocumentWorkspace&) = delete;
    DocumentWorkspace& operator=(const DocumentWorkspace&) = delete;
    DocumentWorkspace(DocumentWorkspace&&) = delete;
    DocumentWorkspace& operator=(DocumentWorkspace&&) = delete;

    [[nodiscard]] std::expected<DocumentId, WorkspaceError>
    open(std::string title, std::string text,
         TextBuffer::NewlineMode mode = TextBuffer::NewlineMode::normalize_crlf);

    [[nodiscard]] std::expected<void, WorkspaceError> select(DocumentId id);
    [[nodiscard]] std::expected<void, WorkspaceError>
    close(DocumentId id, DocumentCloseDecision decision = DocumentCloseDecision::require_clean);
    [[nodiscard]] std::expected<void, WorkspaceError> reopen(DocumentId id);

    // Move an open document immediately before another open document.
    // A null anchor moves it to the end. Moving before itself is a no-op.
    [[nodiscard]] std::expected<void, WorkspaceError>
    move_before(DocumentId id, std::optional<DocumentId> anchor);
    // Titles are owned strings and may be shared by multiple documents.
    [[nodiscard]] std::expected<void, WorkspaceError> rename(DocumentId id, std::string new_title);

    [[nodiscard]] DocumentId active() const noexcept { return active_; }
    [[nodiscard]] bool is_open(DocumentId id) const noexcept;
    // The returned pointer remains valid until workspace destruction. Mutations
    // must go through the workspace to keep dirty tracking and notifications in sync.
    [[nodiscard]] const TextDocument* document(DocumentId id) const noexcept;
    [[nodiscard]] const TextDocument* active_document() const noexcept { return document(active_); }
    [[nodiscard]] bool dirty(DocumentId id) const noexcept;

    [[nodiscard]] std::expected<DocumentEditTransactionResult, DocumentEditError>
    apply_edits(DocumentId id, std::uint64_t expected_version,
                std::span<const SourceEdit> edits, const DocumentEditOptions& options = {});
    [[nodiscard]] std::expected<DocumentEditTransactionResult, DocumentEditError>
    apply_line_edits(DocumentId id, std::uint64_t expected_version,
                     std::span<const LineSourceEdit> edits, const DocumentEditOptions& options = {});

    // Stage edits across open buffers and publish the resulting workspace once.
    [[nodiscard]] std::expected<WorkspaceEditTransactionResult, WorkspaceEditTransactionError>
    apply_workspace_edits(std::span<const WorkspaceDocumentEdit> edits);

    // Call only after the caller has successfully persisted this exact version.
    [[nodiscard]] std::expected<void, WorkspaceError> mark_saved(DocumentId id, std::uint64_t version);
    bool undo(DocumentId id);
    bool redo(DocumentId id);
    [[nodiscard]] std::expected<void, WorkspaceError> set_read_only(DocumentId id, bool value);

    [[nodiscard]] const State<DocumentWorkspaceSnapshot>& state() const noexcept { return state_; }
    [[nodiscard]] Subscription subscribe(std::function<void(const DocumentWorkspaceSnapshot&)> callback) {
        return state_.subscribe(std::move(callback));
    }

private:
    struct Entry {
        Entry(std::string name, std::size_t max_bytes, std::size_t undo_entries, std::size_t undo_bytes)
            : title(std::move(name)), text(max_bytes, undo_entries, undo_bytes) {}
        std::string title;
        TextDocument text;
        std::string saved_text;
        bool open{true};
        [[nodiscard]] bool dirty() const noexcept { return text.text() != saved_text; }
    };

    [[nodiscard]] Entry* find_open(DocumentId id) noexcept;
    [[nodiscard]] const Entry* find(DocumentId id) const noexcept;
    [[nodiscard]] DocumentEditError edit_error(DocumentId id, std::uint64_t version) const;
    void activate(DocumentId id);
    void publish();

    std::map<DocumentId, std::unique_ptr<Entry>> entries_;
    std::vector<DocumentId> order_;
    std::vector<DocumentId> recent_;
    DocumentId active_{};
    DocumentId next_id_{1};
    std::uint64_t revision_{};
    std::size_t max_bytes_, undo_entries_, undo_bytes_;
    State<DocumentWorkspaceSnapshot> state_;
};

} // namespace cx::gpui
