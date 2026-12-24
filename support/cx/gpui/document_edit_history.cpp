#include "document_edit_history.hpp"

#include <limits>
#include <utility>

namespace cx::gpui {

DocumentEditHistory::DocumentEditHistory(std::size_t max_bytes, std::size_t entry_limit,
                                         std::size_t byte_limit)
    : buffer_(max_bytes, 0, 0), entry_limit_(entry_limit), byte_limit_(byte_limit) {}

TextBuffer::Status DocumentEditHistory::set_selection(std::size_t anchor, std::size_t caret) noexcept {
    return buffer_.set_selection(anchor, caret);
}

TextBuffer::Status DocumentEditHistory::set_grapheme_selection(std::size_t anchor, std::size_t caret) noexcept {
    return buffer_.set_grapheme_selection(anchor, caret);
}

TextBuffer::Status DocumentEditHistory::reset(std::string_view text, TextBuffer::NewlineMode mode) {
    const auto status = buffer_.set_text(text, mode);
    if (status == TextBuffer::Status::ok) {
        ++version_;
        clear_history();
    }
    return status;
}

DocumentEditHistory::Snapshot DocumentEditHistory::snapshot(const TextBuffer& buffer) {
    return {buffer.text(), buffer.anchor(), buffer.caret()};
}

bool DocumentEditHistory::restore(const Snapshot& state) {
    TextBuffer restored(buffer_.max_bytes(), 0, 0);
    if (restored.set_text(state.text) != TextBuffer::Status::ok ||
        restored.set_selection(state.anchor, state.caret) != TextBuffer::Status::ok) {
        return false;
    }
    buffer_ = std::move(restored);
    ++version_;
    return true;
}

std::expected<DocumentEditTransactionResult, DocumentEditError>
DocumentEditHistory::apply_edits(std::uint64_t expected_version, std::span<const SourceEdit> edits,
                                 const DocumentEditOptions& options) {
    const DocumentEditBatch batch{edits};
    return apply_group(expected_version, std::span<const DocumentEditBatch>(&batch, 1), options);
}

std::expected<DocumentEditTransactionResult, DocumentEditError>
DocumentEditHistory::apply_group(std::uint64_t expected_version, std::span<const DocumentEditBatch> batches,
                                  const DocumentEditOptions& options) {
    if (expected_version != version_) {
        return std::unexpected(DocumentEditError{DocumentEditStatus::stale_version, 0,
                                                expected_version, version_, "Document version is stale"});
    }

    // Stage changes using the same validation and selection mapping as ordinary
    // text edits. The live buffer is untouched until every batch succeeds.
    TextBuffer staged(buffer_.max_bytes(), 0, 0);
    staged.set_text(buffer_.text());
    staged.set_selection(buffer_.anchor(), buffer_.caret());
    auto staged_version = version_;
    std::size_t applied = 0;
    for (const auto& batch : batches) {
        auto result = apply_text_edits(staged, staged_version, staged_version, batch.edits, options);
        if (!result) return std::unexpected(result.error());
        applied += result->applied_edits;
    }

    const auto previous = version_;
    const bool changed = staged.text() != buffer_.text();
    if (changed) {
        Entry entry{snapshot(buffer_), snapshot(staged), 0};
        const auto before_size = entry.before.text.size();
        const auto after_size = entry.after.text.size();
        // A transaction larger than the byte budget cannot be retained.
        const bool retain = entry_limit_ != 0 && before_size <= byte_limit_ &&
                            after_size <= byte_limit_ - before_size;
        if (retain) {
            entry.cost = before_size + after_size;
            while (!undo_.empty() && (undo_.size() >= entry_limit_ ||
                   undo_bytes_ > byte_limit_ - entry.cost)) {
                undo_bytes_ -= undo_.front().cost;
                undo_.pop_front();
            }
            undo_bytes_ += entry.cost;
            undo_.push_back(std::move(entry));
        } else {
            undo_.clear();
            undo_bytes_ = 0;
        }
        redo_.clear();
        buffer_ = std::move(staged);
        ++version_;
    } else {
        buffer_.set_selection(staged.anchor(), staged.caret());
    }
    return DocumentEditTransactionResult{previous, version_, changed, applied, anchor(), caret()};
}

bool DocumentEditHistory::undo() {
    if (undo_.empty() || !restore(undo_.back().before)) return false;
    undo_bytes_ -= undo_.back().cost;
    redo_.push_back(std::move(undo_.back()));
    undo_.pop_back();
    return true;
}

bool DocumentEditHistory::redo() {
    if (redo_.empty() || !restore(redo_.back().after)) return false;
    undo_bytes_ += redo_.back().cost;
    undo_.push_back(std::move(redo_.back()));
    redo_.pop_back();
    return true;
}

void DocumentEditHistory::clear_history() noexcept {
    undo_.clear();
    redo_.clear();
    undo_bytes_ = 0;
}

void DocumentEditHistory::trim() noexcept {
    while (!undo_.empty() && (undo_.size() > entry_limit_ || undo_bytes_ > byte_limit_)) {
        undo_bytes_ -= undo_.front().cost;
        undo_.pop_front();
    }
    // Redo entries depend on the preceding entries in the chain. Discard the
    // farthest redo first when limits are reduced.
    std::size_t count = undo_.size();
    std::size_t bytes = undo_bytes_;
    std::size_t keep = 0;
    for (auto it = redo_.rbegin(); it != redo_.rend(); ++it) {
        if (count >= entry_limit_ || it->cost > byte_limit_ - bytes) break;
        ++count;
        bytes += it->cost;
        ++keep;
    }
    while (redo_.size() > keep) redo_.pop_front();
}

void DocumentEditHistory::set_limits(std::size_t entry_limit, std::size_t byte_limit) noexcept {
    entry_limit_ = entry_limit;
    byte_limit_ = byte_limit;
    trim();
}

} // namespace cx::gpui
