#pragma once

#include "text_buffer.hpp"
#include "text_editor.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::gpui {

// Byte-offset replacement over [begin, end) in a UTF-8 LF-normalized document.
struct SourceEdit {
    std::size_t begin{};
    std::size_t end{};
    std::string new_text;
};

// Line/byte-column range matching TextBuffer::LinePosition semantics.
struct LinePositionRange {
    TextBuffer::LinePosition begin{};
    TextBuffer::LinePosition end{};
};

struct LineSourceEdit {
    LinePositionRange range{};
    std::string new_text;
};

enum class DocumentEditStatus {
    ok,
    stale_version,
    invalid_range,
    overlapping_edits,
    invalid_boundary,
    invalid_utf8,
    too_large,
    read_only,
    active_composition
};

struct DocumentEditError {
    DocumentEditStatus status{DocumentEditStatus::ok};
    std::size_t edit_index{};
    std::uint64_t expected_version{};
    std::uint64_t actual_version{};
    std::string message;
};

// Gravity for a collapsed caret positioned exactly at a pure insertion [p, p).
enum class CursorGravity {
    right,
    left
};

struct DocumentEditOptions {
    CursorGravity insertion_gravity{CursorGravity::right};
    bool align_graphemes{false};
    TextBuffer::NewlineMode newline_mode{TextBuffer::NewlineMode::preserve_lf};
};

struct DocumentEditTransactionResult {
    std::uint64_t previous_version{};
    std::uint64_t new_version{};
    bool changed{};
    std::size_t applied_edits{};
    std::size_t anchor{};
    std::size_t caret{};
};

// Converts a 0-based (line, byte-column) position to a UTF-8 byte offset.
[[nodiscard]] std::expected<std::size_t, DocumentEditError>
line_position_to_byte(const TextBuffer& buffer, TextBuffer::LinePosition position);

// Resolves a single line/column edit against the current buffer state.
[[nodiscard]] std::expected<SourceEdit, DocumentEditError>
resolve_line_edit(const TextBuffer& buffer, const LineSourceEdit& edit, std::size_t edit_index = 0);

// Resolves a batch of line/column edits against the current buffer state.
[[nodiscard]] std::expected<std::vector<SourceEdit>, DocumentEditError>
resolve_line_edits(const TextBuffer& buffer, std::span<const LineSourceEdit> edits);

// Atomically validates and applies versioned, non-overlapping UTF-8 edits to a TextBuffer.
// Uses a single covering TextBuffer::replace_range call so TextBuffer::undo()/redo()
// reverts or re-applies the entire multi-range batch as one transaction.
[[nodiscard]] std::expected<DocumentEditTransactionResult, DocumentEditError>
apply_text_edits(TextBuffer& buffer,
                 std::uint64_t& version,
                 std::uint64_t expected_version,
                 std::span<const SourceEdit> edits,
                 const DocumentEditOptions& options = {});

// Convenience overload accepting line/column edits on a TextBuffer.
[[nodiscard]] std::expected<DocumentEditTransactionResult, DocumentEditError>
apply_line_edits(TextBuffer& buffer,
                 std::uint64_t& version,
                 std::uint64_t expected_version,
                 std::span<const LineSourceEdit> edits,
                 const DocumentEditOptions& options = {});

// Atomically validates and applies versioned, non-overlapping UTF-8 edits to a TextEditorState
// using its public API (checking read_only(), composing(), and generation() == expected_version).
[[nodiscard]] std::expected<DocumentEditTransactionResult, DocumentEditError>
apply_text_edits(TextEditorState& editor,
                 std::uint64_t expected_version,
                 std::span<const SourceEdit> edits,
                 const DocumentEditOptions& options = {});

// Convenience overload accepting line/column edits on a TextEditorState.
[[nodiscard]] std::expected<DocumentEditTransactionResult, DocumentEditError>
apply_line_edits(TextEditorState& editor,
                 std::uint64_t expected_version,
                 std::span<const LineSourceEdit> edits,
                 const DocumentEditOptions& options = {});

// Owns a TextBuffer with a monotonically increasing version and transaction-aware
// undo/redo that restores both document text and exact pre-/post-transaction anchor/caret.
class TextDocument {
public:
    explicit TextDocument(std::size_t max_bytes = 1U << 20,
                          std::size_t undo_entries = 128,
                          std::size_t undo_bytes = 8U << 20);

    [[nodiscard]] const TextBuffer& buffer() const noexcept { return buffer_; }
    [[nodiscard]] const std::string& text() const noexcept { return buffer_.text(); }
    [[nodiscard]] std::uint64_t version() const noexcept { return version_; }
    [[nodiscard]] std::size_t anchor() const noexcept { return buffer_.anchor(); }
    [[nodiscard]] std::size_t caret() const noexcept { return buffer_.caret(); }
    [[nodiscard]] TextBuffer::Selection selection() const noexcept { return buffer_.selection(); }
    [[nodiscard]] bool has_selection() const noexcept { return buffer_.has_selection(); }
    [[nodiscard]] bool read_only() const noexcept { return read_only_; }
    [[nodiscard]] bool can_undo() const noexcept { return buffer_.can_undo(); }
    [[nodiscard]] bool can_redo() const noexcept { return buffer_.can_redo(); }

    void set_read_only(bool value) noexcept { read_only_ = value; }

    TextBuffer::Status set_text(std::string_view value,
                                TextBuffer::NewlineMode mode = TextBuffer::NewlineMode::preserve_lf);
    TextBuffer::Status set_selection(std::size_t anchor, std::size_t caret) noexcept;
    TextBuffer::Status set_grapheme_selection(std::size_t anchor, std::size_t caret) noexcept;

    TextBuffer::Status insert(std::string_view value);
    TextBuffer::Status replace_selection(std::string_view value);
    bool erase_selection();
    bool backspace();
    bool erase_forward();

    [[nodiscard]] std::expected<DocumentEditTransactionResult, DocumentEditError>
    apply_edits(std::uint64_t expected_version,
                std::span<const SourceEdit> edits,
                const DocumentEditOptions& options = {});

    [[nodiscard]] std::expected<DocumentEditTransactionResult, DocumentEditError>
    apply_line_edits(std::uint64_t expected_version,
                     std::span<const LineSourceEdit> edits,
                     const DocumentEditOptions& options = {});

    bool undo();
    bool redo();
    void clear_history() noexcept;

private:
    struct HistoryEntry {
        std::size_t before_anchor{};
        std::size_t before_caret{};
        std::size_t after_anchor{};
        std::size_t after_caret{};
        std::size_t cost{};
    };

    void record_history(std::size_t before_bytes,
                        std::size_t before_anchor,
                        std::size_t before_caret,
                        std::size_t after_bytes,
                        std::size_t after_anchor,
                        std::size_t after_caret);

    TextBuffer buffer_;
    std::size_t undo_entries_;
    std::size_t undo_bytes_;
    std::size_t history_bytes_{};
    std::uint64_t version_{};
    bool read_only_{false};
    std::vector<HistoryEntry> undo_history_;
    std::vector<HistoryEntry> redo_history_;
};

} // namespace cx::gpui
