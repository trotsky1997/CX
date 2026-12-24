#pragma once

#include "text_document_edits.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace cx::gpui {

// Each batch uses byte offsets in the document produced by the preceding batch.
struct DocumentEditBatch {
    std::span<const SourceEdit> edits;
};

// Owns a buffer and its transaction history. All text mutations go through this
// object so that versions and history remain synchronized.
class DocumentEditHistory {
public:
    explicit DocumentEditHistory(std::size_t max_bytes = 1U << 20,
                                 std::size_t entry_limit = 128,
                                 std::size_t byte_limit = 8U << 20);

    DocumentEditHistory(const DocumentEditHistory&) = delete;
    DocumentEditHistory& operator=(const DocumentEditHistory&) = delete;
    DocumentEditHistory(DocumentEditHistory&&) = delete;
    DocumentEditHistory& operator=(DocumentEditHistory&&) = delete;

    [[nodiscard]] const TextBuffer& buffer() const noexcept { return buffer_; }
    [[nodiscard]] const std::string& text() const noexcept { return buffer_.text(); }
    [[nodiscard]] std::uint64_t version() const noexcept { return version_; }
    [[nodiscard]] std::size_t anchor() const noexcept { return buffer_.anchor(); }
    [[nodiscard]] std::size_t caret() const noexcept { return buffer_.caret(); }
    [[nodiscard]] bool can_undo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool can_redo() const noexcept { return !redo_.empty(); }

    TextBuffer::Status set_selection(std::size_t anchor, std::size_t caret) noexcept;
    TextBuffer::Status set_grapheme_selection(std::size_t anchor, std::size_t caret) noexcept;

    // Replaces the document, increments the version and discards both histories
    // on success. Failure leaves the document and history unchanged.
    TextBuffer::Status reset(std::string_view text = {},
                             TextBuffer::NewlineMode mode = TextBuffer::NewlineMode::preserve_lf);

    [[nodiscard]] std::expected<DocumentEditTransactionResult, DocumentEditError>
    apply_edits(std::uint64_t expected_version, std::span<const SourceEdit> edits,
                const DocumentEditOptions& options = {});

    // All batches succeed together and form one undo entry. A failed batch
    // leaves the live document, selection, version and history unchanged.
    [[nodiscard]] std::expected<DocumentEditTransactionResult, DocumentEditError>
    apply_group(std::uint64_t expected_version, std::span<const DocumentEditBatch> batches,
                const DocumentEditOptions& options = {});

    bool undo();
    bool redo();
    void clear_history() noexcept;
    void set_limits(std::size_t entry_limit, std::size_t byte_limit) noexcept;

private:
    struct Snapshot {
        std::string text;
        std::size_t anchor{};
        std::size_t caret{};
    };
    struct Entry {
        Snapshot before;
        Snapshot after;
        std::size_t cost{};
    };

    [[nodiscard]] static Snapshot snapshot(const TextBuffer& buffer);
    bool restore(const Snapshot& state);
    void trim() noexcept;

    TextBuffer buffer_;
    std::uint64_t version_{};
    std::size_t entry_limit_;
    std::size_t byte_limit_;
    std::size_t undo_bytes_{};
    std::deque<Entry> undo_;
    std::deque<Entry> redo_;
};

} // namespace cx::gpui
