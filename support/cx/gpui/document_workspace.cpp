#include "document_workspace.hpp"

#include "tabs.hpp"

#include <algorithm>
#include <utility>

namespace cx::gpui {

DocumentWorkspace::DocumentWorkspace(std::size_t max_bytes, std::size_t undo_entries,
                                     std::size_t undo_bytes)
    : max_bytes_(max_bytes), undo_entries_(undo_entries), undo_bytes_(undo_bytes),
      state_(DocumentWorkspaceSnapshot{}) {}

const DocumentWorkspace::Entry* DocumentWorkspace::find(DocumentId id) const noexcept {
    const auto it = entries_.find(id);
    return it == entries_.end() ? nullptr : it->second.get();
}

DocumentWorkspace::Entry* DocumentWorkspace::find_open(DocumentId id) noexcept {
    const auto it = entries_.find(id);
    return it == entries_.end() || !it->second->open ? nullptr : it->second.get();
}

bool DocumentWorkspace::is_open(DocumentId id) const noexcept {
    const auto* entry = find(id);
    return entry && entry->open;
}

const TextDocument* DocumentWorkspace::document(DocumentId id) const noexcept {
    const auto* entry = find(id);
    return entry ? &entry->text : nullptr;
}

bool DocumentWorkspace::dirty(DocumentId id) const noexcept {
    const auto* entry = find(id);
    return entry && entry->dirty();
}

void DocumentWorkspace::activate(DocumentId id) {
    recent_.erase(std::remove(recent_.begin(), recent_.end(), id), recent_.end());
    recent_.insert(recent_.begin(), id);
    active_ = id;
}

void DocumentWorkspace::publish() {
    DocumentWorkspaceSnapshot snapshot;
    snapshot.active = active_;
    snapshot.revision = ++revision_;
    snapshot.documents.reserve(order_.size());
    for (const auto id : order_) {
        const auto& entry = *entries_.at(id);
        snapshot.documents.push_back({id, entry.title, entry.text.version(), entry.dirty()});
    }
    state_.set(std::move(snapshot));
}

std::expected<DocumentId, WorkspaceError>
DocumentWorkspace::open(std::string title, std::string text, TextBuffer::NewlineMode mode) {
    if (order_.size() >= Tabs::capacity) return std::unexpected(WorkspaceError::capacity_exceeded);
    if (!next_id_) return std::unexpected(WorkspaceError::id_exhausted);
    auto entry = std::make_unique<Entry>(std::move(title), max_bytes_, undo_entries_, undo_bytes_);
    const auto status = entry->text.set_text(text, mode);
    if (status != TextBuffer::Status::ok) {
        return std::unexpected(status == TextBuffer::Status::too_large
                                   ? WorkspaceError::too_large : WorkspaceError::invalid_utf8);
    }
    entry->saved_text = entry->text.text();
    const auto id = next_id_++;
    entries_.emplace(id, std::move(entry));
    order_.push_back(id);
    activate(id);
    publish();
    return id;
}

std::expected<void, WorkspaceError> DocumentWorkspace::select(DocumentId id) {
    if (!find_open(id)) return std::unexpected(find(id) ? WorkspaceError::not_open : WorkspaceError::unknown_document);
    if (active_ != id) {
        activate(id);
        publish();
    }
    return {};
}

std::expected<void, WorkspaceError>
DocumentWorkspace::move_before(DocumentId id, std::optional<DocumentId> anchor) {
    if (!find_open(id)) return std::unexpected(find(id) ? WorkspaceError::not_open : WorkspaceError::unknown_document);
    if (anchor && !find_open(*anchor))
        return std::unexpected(find(*anchor) ? WorkspaceError::not_open : WorkspaceError::unknown_document);
    if (anchor && *anchor == id) return {};

    const auto from = std::find(order_.begin(), order_.end(), id);
    const auto before = anchor ? std::find(order_.begin(), order_.end(), *anchor) : order_.end();
    // Both IDs are open and therefore present in order_.
    if (from < before) {
        if (from + 1 == before) return {};
        std::rotate(from, from + 1, before);
    } else {
        std::rotate(before, from, from + 1);
    }
    publish();
    return {};
}

std::expected<void, WorkspaceError> DocumentWorkspace::rename(DocumentId id, std::string new_title) {
    auto* entry = find_open(id);
    if (!entry) return std::unexpected(find(id) ? WorkspaceError::not_open : WorkspaceError::unknown_document);
    if (entry->title != new_title) {
        entry->title = std::move(new_title);
        publish();
    }
    return {};
}

std::expected<void, WorkspaceError>
DocumentWorkspace::close(DocumentId id, DocumentCloseDecision decision) {
    auto* entry = find_open(id);
    if (!entry) return std::unexpected(find(id) ? WorkspaceError::not_open : WorkspaceError::unknown_document);
    if (decision == DocumentCloseDecision::cancel) return std::unexpected(WorkspaceError::close_cancelled);
    if (entry->dirty()) {
        if (decision != DocumentCloseDecision::discard) return std::unexpected(WorkspaceError::unsaved_changes);
        // Discard restores the saved contents. set_text clears undo history and
        // advances the document version, invalidating outstanding edits.
        const auto status = entry->text.set_text(entry->saved_text);
        if (status != TextBuffer::Status::ok) return std::unexpected(WorkspaceError::too_large);
    }
    entry->open = false;
    order_.erase(std::remove(order_.begin(), order_.end(), id), order_.end());
    recent_.erase(std::remove(recent_.begin(), recent_.end(), id), recent_.end());
    if (active_ == id) active_ = recent_.empty() ? 0 : recent_.front();
    publish();
    return {};
}

std::expected<void, WorkspaceError> DocumentWorkspace::reopen(DocumentId id) {
    const auto it = entries_.find(id);
    if (it == entries_.end()) return std::unexpected(WorkspaceError::unknown_document);
    if (it->second->open) return std::unexpected(WorkspaceError::already_open);
    if (order_.size() >= Tabs::capacity) return std::unexpected(WorkspaceError::capacity_exceeded);
    it->second->open = true;
    order_.push_back(id);
    activate(id);
    publish();
    return {};
}

DocumentEditError DocumentWorkspace::edit_error(DocumentId id, std::uint64_t version) const {
    const auto* entry = find(id);
    return {DocumentEditStatus::invalid_range, 0, version, entry ? entry->text.version() : 0,
            entry ? "Document is closed" : "Unknown document ID"};
}

std::expected<DocumentEditTransactionResult, DocumentEditError>
DocumentWorkspace::apply_edits(DocumentId id, std::uint64_t expected_version,
                               std::span<const SourceEdit> edits, const DocumentEditOptions& options) {
    auto* entry = find_open(id);
    if (!entry) return std::unexpected(edit_error(id, expected_version));
    auto result = entry->text.apply_edits(expected_version, edits, options);
    if (result && result->changed) publish();
    return result;
}

std::expected<DocumentEditTransactionResult, DocumentEditError>
DocumentWorkspace::apply_line_edits(DocumentId id, std::uint64_t expected_version,
                                    std::span<const LineSourceEdit> edits, const DocumentEditOptions& options) {
    auto* entry = find_open(id);
    if (!entry) return std::unexpected(edit_error(id, expected_version));
    auto result = entry->text.apply_line_edits(expected_version, edits, options);
    if (result && result->changed) publish();
    return result;
}

std::expected<void, WorkspaceError> DocumentWorkspace::mark_saved(DocumentId id, std::uint64_t version) {
    auto* entry = find_open(id);
    if (!entry) return std::unexpected(find(id) ? WorkspaceError::not_open : WorkspaceError::unknown_document);
    if (entry->text.version() != version) return std::unexpected(WorkspaceError::stale_version);
    if (entry->dirty()) {
        entry->saved_text = entry->text.text();
        publish();
    }
    return {};
}

bool DocumentWorkspace::undo(DocumentId id) {
    auto* entry = find_open(id);
    if (!entry || entry->text.read_only() || !entry->text.undo()) return false;
    publish();
    return true;
}

bool DocumentWorkspace::redo(DocumentId id) {
    auto* entry = find_open(id);
    if (!entry || entry->text.read_only() || !entry->text.redo()) return false;
    publish();
    return true;
}

std::expected<void, WorkspaceError> DocumentWorkspace::set_read_only(DocumentId id, bool value) {
    auto* entry = find_open(id);
    if (!entry) return std::unexpected(find(id) ? WorkspaceError::not_open : WorkspaceError::unknown_document);
    if (entry->text.read_only() != value) {
        entry->text.set_read_only(value);
        publish();
    }
    return {};
}

} // namespace cx::gpui
