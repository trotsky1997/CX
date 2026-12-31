#include "text_document_edits.hpp"

#include <algorithm>
#include <tuple>
#include <utility>

namespace cx::gpui {
namespace {

constexpr bool is_continuation(char c) noexcept {
    return (static_cast<unsigned char>(c) & 0xc0U) == 0x80U;
}

bool decode_utf8(std::string_view s, std::size_t i, std::size_t& width) noexcept {
    const auto b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80U) {
        width = 1;
        return true;
    }
    if (b0 >= 0xc2U && b0 <= 0xdfU) {
        width = 2;
    } else if (b0 >= 0xe0U && b0 <= 0xefU) {
        width = 3;
    } else if (b0 >= 0xf0U && b0 <= 0xf4U) {
        width = 4;
    } else {
        return false;
    }
    if (i + width > s.size()) {
        return false;
    }
    for (std::size_t j = 1; j < width; ++j) {
        if (!is_continuation(s[i + j])) {
            return false;
        }
    }
    const auto b1 = static_cast<unsigned char>(s[i + 1]);
    return !((b0 == 0xe0U && b1 < 0xa0U) ||
             (b0 == 0xedU && b1 >= 0xa0U) ||
             (b0 == 0xf0U && b1 < 0x90U) ||
             (b0 == 0xf4U && b1 >= 0x90U));
}

bool is_valid_lf_utf8(std::string_view s) noexcept {
    for (std::size_t i = 0, width = 0; i < s.size(); i += width) {
        if (!decode_utf8(s, i, width) || s[i] == '\r') {
            return false;
        }
    }
    return true;
}

bool normalize_and_validate_utf8(std::string_view input,
                                 TextBuffer::NewlineMode mode,
                                 std::string& normalized_out) {
    if (mode == TextBuffer::NewlineMode::preserve_lf) {
        return is_valid_lf_utf8(input);
    }
    normalized_out.clear();
    normalized_out.reserve(input.size());
    for (std::size_t i = 0; i < input.size();) {
        if (input[i] == '\r') {
            if (i + 1 >= input.size() || input[i + 1] != '\n') {
                return false;
            }
            normalized_out.push_back('\n');
            i += 2;
            continue;
        }
        std::size_t width{};
        if (!decode_utf8(input, i, width)) {
            return false;
        }
        normalized_out.append(input.substr(i, width));
        i += width;
    }
    return true;
}

bool is_utf8_boundary(std::string_view s, std::size_t offset) noexcept {
    return offset <= s.size() && (offset == s.size() || !is_continuation(s[offset]));
}

std::size_t floor_utf8_boundary(std::string_view s, std::size_t offset) noexcept {
    offset = std::min(offset, s.size());
    while (offset > 0 && offset < s.size() && is_continuation(s[offset])) {
        --offset;
    }
    return offset;
}

struct PreparedEdit {
    std::size_t begin{};
    std::size_t end{};
    std::size_t original_index{};
    std::string_view text;
};

struct PreparedTransaction {
    bool changed{};
    std::size_t applied_edits{};
    std::size_t span_begin{};
    std::size_t span_end{};
    std::string span_replacement;
    std::size_t mapped_anchor{};
    std::size_t mapped_caret{};
};

enum class PointRole { collapsed, selection_begin, selection_end };

std::size_t map_offset(std::size_t orig_pos,
                       PointRole role,
                       std::span<const PreparedEdit> edits,
                       CursorGravity gravity) noexcept {
    std::size_t added = 0;
    std::size_t removed = 0;
    for (const auto& e : edits) {
        if (orig_pos < e.begin) {
            break;
        }
        if (e.begin == e.end && orig_pos == e.begin) {
            const bool shift_past =
                (role == PointRole::selection_begin) ||
                (role == PointRole::collapsed && gravity == CursorGravity::right);
            if (shift_past) {
                added += e.text.size();
            }
            continue;
        }
        if (e.begin < e.end && orig_pos == e.begin) {
            break;
        }
        if (orig_pos < e.end) {
            const std::size_t rel = std::min(orig_pos - e.begin, e.text.size());
            const std::size_t snapped = floor_utf8_boundary(e.text, rel);
            return (e.begin - removed) + added + snapped;
        }
        added += e.text.size();
        removed += (e.end - e.begin);
    }
    return (orig_pos - removed) + added;
}

std::pair<std::size_t, std::size_t> align_selection_on_buffer(const TextBuffer& buffer,
                                                              std::size_t anchor,
                                                              std::size_t caret) noexcept {
    const std::size_t size = buffer.text().size();
    auto is_grapheme_boundary = [&](std::size_t offset) noexcept {
        if (offset == 0 || offset >= size) {
            return offset == size;
        }
        return buffer.next_grapheme(buffer.previous_grapheme(offset)) == offset;
    };
    auto floor_grapheme = [&](std::size_t offset) noexcept {
        if (offset >= size) {
            return size;
        }
        return is_grapheme_boundary(offset) ? offset : buffer.previous_grapheme(offset);
    };
    auto ceil_grapheme = [&](std::size_t offset) noexcept {
        if (offset >= size) {
            return size;
        }
        return is_grapheme_boundary(offset) ? offset : buffer.next_grapheme(buffer.previous_grapheme(offset));
    };

    if (anchor == caret) {
        const std::size_t aligned = ceil_grapheme(caret);
        return {aligned, aligned};
    }
    if (anchor < caret) {
        return {floor_grapheme(anchor), ceil_grapheme(caret)};
    }
    return {ceil_grapheme(anchor), floor_grapheme(caret)};
}

DocumentEditError make_stale_error(std::uint64_t expected_version,
                                   std::uint64_t actual_version) {
    return DocumentEditError{
        DocumentEditStatus::stale_version,
        0,
        expected_version,
        actual_version,
        "stale document version: expected " + std::to_string(expected_version) +
            ", actual " + std::to_string(actual_version)
    };
}

DocumentEditError map_buffer_status(TextBuffer::Status status,
                                    std::uint64_t expected_version,
                                    std::uint64_t actual_version) {
    switch (status) {
        case TextBuffer::Status::invalid_utf8:
            return {DocumentEditStatus::invalid_utf8, 0, expected_version, actual_version, "invalid UTF-8 sequence"};
        case TextBuffer::Status::invalid_boundary:
            return {DocumentEditStatus::invalid_boundary, 0, expected_version, actual_version, "invalid UTF-8 boundary"};
        case TextBuffer::Status::too_large:
            return {DocumentEditStatus::too_large, 0, expected_version, actual_version, "document exceeds max_bytes"};
        case TextBuffer::Status::ok:
            return {DocumentEditStatus::ok, 0, expected_version, actual_version, {}};
    }
    return {DocumentEditStatus::invalid_utf8, 0, expected_version, actual_version, "unknown buffer error"};
}

std::expected<PreparedTransaction, DocumentEditError>
prepare_transaction(std::string_view text,
                    std::size_t max_bytes,
                    std::uint64_t expected_version,
                    std::uint64_t actual_version,
                    std::size_t anchor,
                    std::size_t caret,
                    std::span<const SourceEdit> edits,
                    const DocumentEditOptions& options) {
    if (expected_version != actual_version) {
        return std::unexpected(make_stale_error(expected_version, actual_version));
    }

    if (edits.empty()) {
        return PreparedTransaction{false, 0, 0, 0, {}, anchor, caret};
    }

    std::vector<std::string> normalized_storage;
    if (options.newline_mode == TextBuffer::NewlineMode::normalize_crlf) {
        normalized_storage.resize(edits.size());
    }

    std::vector<PreparedEdit> indexed;
    indexed.reserve(edits.size());

    for (std::size_t i = 0; i < edits.size(); ++i) {
        const auto& e = edits[i];
        if (e.begin > e.end || e.end > text.size()) {
            return std::unexpected(DocumentEditError{
                DocumentEditStatus::invalid_range,
                i,
                expected_version,
                actual_version,
                "edit range [" + std::to_string(e.begin) + ", " + std::to_string(e.end) +
                    ") out of bounds for document size " + std::to_string(text.size())
            });
        }
        if (!is_utf8_boundary(text, e.begin) || !is_utf8_boundary(text, e.end)) {
            return std::unexpected(DocumentEditError{
                DocumentEditStatus::invalid_boundary,
                i,
                expected_version,
                actual_version,
                "edit range [" + std::to_string(e.begin) + ", " + std::to_string(e.end) +
                    ") splits a UTF-8 code point"
            });
        }

        std::string_view replacement_view = e.new_text;
        if (options.newline_mode == TextBuffer::NewlineMode::normalize_crlf) {
            if (!normalize_and_validate_utf8(e.new_text, options.newline_mode, normalized_storage[i])) {
                return std::unexpected(DocumentEditError{
                    DocumentEditStatus::invalid_utf8,
                    i,
                    expected_version,
                    actual_version,
                    "edit replacement contains invalid UTF-8 or lone CR byte"
                });
            }
            replacement_view = normalized_storage[i];
        } else if (!is_valid_lf_utf8(e.new_text)) {
            return std::unexpected(DocumentEditError{
                DocumentEditStatus::invalid_utf8,
                i,
                expected_version,
                actual_version,
                "edit replacement contains invalid UTF-8 or forbidden CR byte"
            });
        }

        indexed.push_back(PreparedEdit{e.begin, e.end, i, replacement_view});
    }

    std::stable_sort(indexed.begin(), indexed.end(), [](const PreparedEdit& a, const PreparedEdit& b) noexcept {
        if (a.begin != b.begin) {
            return a.begin < b.begin;
        }
        return a.end < b.end;
    });

    for (std::size_t i = 1; i < indexed.size(); ++i) {
        if (indexed[i - 1].end > indexed[i].begin) {
            return std::unexpected(DocumentEditError{
                DocumentEditStatus::overlapping_edits,
                indexed[i].original_index,
                expected_version,
                actual_version,
                "edit [" + std::to_string(indexed[i].begin) + ", " + std::to_string(indexed[i].end) +
                    ") overlaps previous edit [" + std::to_string(indexed[i - 1].begin) + ", " +
                    std::to_string(indexed[i - 1].end) + ")"
            });
        }
    }

    std::size_t removed_bytes = 0;
    for (const auto& e : indexed) {
        removed_bytes += (e.end - e.begin);
    }
    const std::size_t base_remaining = text.size() - removed_bytes;
    if (base_remaining > max_bytes) {
        return std::unexpected(DocumentEditError{
            DocumentEditStatus::too_large,
            0,
            expected_version,
            actual_version,
            "document size exceeds max_bytes limit"
        });
    }

    std::size_t running_total = base_remaining;
    for (const auto& e : indexed) {
        if (e.text.size() > max_bytes - running_total) {
            return std::unexpected(DocumentEditError{
                DocumentEditStatus::too_large,
                e.original_index,
                expected_version,
                actual_version,
                "resulting document exceeds max_bytes limit"
            });
        }
        running_total += e.text.size();
    }

    std::vector<PreparedEdit> effective;
    effective.reserve(indexed.size());
    for (const auto& e : indexed) {
        const std::size_t old_len = e.end - e.begin;
        if (old_len == e.text.size() && text.compare(e.begin, old_len, e.text) == 0) {
            continue;
        }
        effective.push_back(e);
    }

    if (effective.empty()) {
        return PreparedTransaction{false, 0, 0, 0, {}, anchor, caret};
    }

    const std::size_t span_begin = effective.front().begin;
    const std::size_t span_end = effective.back().end;

    std::size_t span_removed = 0;
    std::size_t span_added = 0;
    for (const auto& e : effective) {
        span_removed += (e.end - e.begin);
        span_added += e.text.size();
    }

    std::string span_replacement;
    span_replacement.reserve((span_end - span_begin) - span_removed + span_added);

    std::size_t cursor = span_begin;
    for (const auto& e : effective) {
        span_replacement.append(text.substr(cursor, e.begin - cursor));
        span_replacement.append(e.text);
        cursor = e.end;
    }
    span_replacement.append(text.substr(cursor, span_end - cursor));

    std::size_t mapped_anchor{};
    std::size_t mapped_caret{};
    if (anchor == caret) {
        mapped_anchor = mapped_caret = map_offset(caret, PointRole::collapsed, effective, options.insertion_gravity);
    } else if (anchor < caret) {
        mapped_anchor = map_offset(anchor, PointRole::selection_begin, effective, options.insertion_gravity);
        mapped_caret = map_offset(caret, PointRole::selection_end, effective, options.insertion_gravity);
    } else {
        mapped_caret = map_offset(caret, PointRole::selection_begin, effective, options.insertion_gravity);
        mapped_anchor = map_offset(anchor, PointRole::selection_end, effective, options.insertion_gravity);
    }

    return PreparedTransaction{
        true,
        effective.size(),
        span_begin,
        span_end,
        std::move(span_replacement),
        mapped_anchor,
        mapped_caret
    };
}

} // namespace

std::expected<std::size_t, DocumentEditError>
line_position_to_byte(const TextBuffer& buffer, TextBuffer::LinePosition position) {
    if (position.line >= buffer.line_count()) {
        return std::unexpected(DocumentEditError{
            DocumentEditStatus::invalid_range,
            0,
            0,
            0,
            "line " + std::to_string(position.line) + " out of range"
        });
    }

    const std::string& text = buffer.text();
    const std::size_t start = buffer.line_start(position.line);
    std::size_t line_end = start;
    while (line_end < text.size() && text[line_end] != '\n') {
        ++line_end;
    }
    const std::size_t line_len = line_end - start;
    if (position.column > line_len) {
        return std::unexpected(DocumentEditError{
            DocumentEditStatus::invalid_range,
            0,
            0,
            0,
            "column " + std::to_string(position.column) + " exceeds line length " + std::to_string(line_len)
        });
    }

    const std::size_t offset = start + position.column;
    if (!is_utf8_boundary(text, offset)) {
        return std::unexpected(DocumentEditError{
            DocumentEditStatus::invalid_boundary,
            0,
            0,
            0,
            "line position splits a UTF-8 code point"
        });
    }
    return offset;
}

std::expected<SourceEdit, DocumentEditError>
resolve_line_edit(const TextBuffer& buffer, const LineSourceEdit& edit, std::size_t edit_index) {
    auto begin_byte = line_position_to_byte(buffer, edit.range.begin);
    if (!begin_byte) {
        auto err = std::move(begin_byte.error());
        err.edit_index = edit_index;
        return std::unexpected(std::move(err));
    }
    auto end_byte = line_position_to_byte(buffer, edit.range.end);
    if (!end_byte) {
        auto err = std::move(end_byte.error());
        err.edit_index = edit_index;
        return std::unexpected(std::move(err));
    }
    if (*begin_byte > *end_byte) {
        return std::unexpected(DocumentEditError{
            DocumentEditStatus::invalid_range,
            edit_index,
            0,
            0,
            "edit start position is after end position"
        });
    }
    return SourceEdit{*begin_byte, *end_byte, edit.new_text};
}

std::expected<std::vector<SourceEdit>, DocumentEditError>
resolve_line_edits(const TextBuffer& buffer, std::span<const LineSourceEdit> edits) {
    std::vector<SourceEdit> resolved;
    resolved.reserve(edits.size());
    for (std::size_t i = 0; i < edits.size(); ++i) {
        auto item = resolve_line_edit(buffer, edits[i], i);
        if (!item) {
            return std::unexpected(std::move(item.error()));
        }
        resolved.push_back(std::move(*item));
    }
    return resolved;
}

std::expected<DocumentEditTransactionResult, DocumentEditError>
apply_text_edits(TextBuffer& buffer,
                 std::uint64_t& version,
                 std::uint64_t expected_version,
                 std::span<const SourceEdit> edits,
                 const DocumentEditOptions& options) {
    auto prep = prepare_transaction(
        buffer.text(),
        buffer.max_bytes(),
        expected_version,
        version,
        buffer.anchor(),
        buffer.caret(),
        edits,
        options);
    if (!prep) {
        return std::unexpected(std::move(prep.error()));
    }

    if (!prep->changed) {
        return DocumentEditTransactionResult{
            version,
            version,
            false,
            0,
            buffer.anchor(),
            buffer.caret()
        };
    }

    if (const auto status = buffer.replace_range(prep->span_begin, prep->span_end,
            prep->span_replacement, prep->mapped_anchor, prep->mapped_caret);
        status != TextBuffer::Status::ok) {
        return std::unexpected(map_buffer_status(status, expected_version, version));
    }
    if (options.align_graphemes) {
        buffer.align_grapheme_selection();
    }

    const std::uint64_t previous_version = version;
    ++version;
    return DocumentEditTransactionResult{
        previous_version,
        version,
        true,
        prep->applied_edits,
        buffer.anchor(),
        buffer.caret()
    };
}

std::expected<DocumentEditTransactionResult, DocumentEditError>
apply_line_edits(TextBuffer& buffer,
                 std::uint64_t& version,
                 std::uint64_t expected_version,
                 std::span<const LineSourceEdit> edits,
                 const DocumentEditOptions& options) {
    if (expected_version != version) {
        return std::unexpected(make_stale_error(expected_version, version));
    }
    auto resolved = resolve_line_edits(buffer, edits);
    if (!resolved) {
        auto err = std::move(resolved.error());
        err.expected_version = expected_version;
        err.actual_version = version;
        return std::unexpected(std::move(err));
    }
    return apply_text_edits(buffer, version, expected_version, *resolved, options);
}

std::expected<DocumentEditTransactionResult, DocumentEditError>
apply_text_edits(TextEditorState& editor,
                 std::uint64_t expected_version,
                 std::span<const SourceEdit> edits,
                 const DocumentEditOptions& options) {
    const std::uint64_t actual_version = editor.generation();
    if (editor.read_only()) {
        return std::unexpected(DocumentEditError{
            DocumentEditStatus::read_only,
            0,
            expected_version,
            actual_version,
            "text editor is read-only"
        });
    }
    if (editor.composing()) {
        return std::unexpected(DocumentEditError{
            DocumentEditStatus::active_composition,
            0,
            expected_version,
            actual_version,
            "cannot apply document edits while IME composition is active"
        });
    }

    auto prep = prepare_transaction(
        editor.text(),
        editor.buffer().max_bytes(),
        expected_version,
        actual_version,
        editor.anchor(),
        editor.caret(),
        edits,
        options);
    if (!prep) {
        return std::unexpected(std::move(prep.error()));
    }

    if (!prep->changed) {
        return DocumentEditTransactionResult{
            actual_version,
            actual_version,
            false,
            0,
            editor.anchor(),
            editor.caret()
        };
    }

    const auto set_res = editor.replace_range(prep->span_begin,prep->span_end,prep->span_replacement,
                                               prep->mapped_anchor,prep->mapped_caret);
    if (set_res != TextEditorResult::changed) {
        DocumentEditStatus mapped_status = DocumentEditStatus::invalid_utf8;
        if (set_res == TextEditorResult::too_large) {
            mapped_status = DocumentEditStatus::too_large;
        } else if (set_res == TextEditorResult::invalid_boundary) {
            mapped_status = DocumentEditStatus::invalid_boundary;
        } else if (set_res == TextEditorResult::read_only) {
            mapped_status = DocumentEditStatus::read_only;
        }
        return std::unexpected(DocumentEditError{
            mapped_status,
            0,
            expected_version,
            editor.generation(),
            editor.last_error().empty() ? "editor rejected updated text" : editor.last_error()
        });
    }

    std::size_t mapped_anchor = prep->mapped_anchor;
    std::size_t mapped_caret = prep->mapped_caret;
    if (options.align_graphemes) {
        std::tie(mapped_anchor, mapped_caret) =
            align_selection_on_buffer(editor.buffer(), mapped_anchor, mapped_caret);
    }

    const auto sel_res = editor.set_selection(mapped_anchor, mapped_caret);
    if (sel_res == TextEditorResult::invalid_utf8 ||
        sel_res == TextEditorResult::invalid_boundary ||
        sel_res == TextEditorResult::too_large ||
        sel_res == TextEditorResult::read_only) {
        return std::unexpected(DocumentEditError{
            DocumentEditStatus::invalid_boundary,
            0,
            expected_version,
            editor.generation(),
            editor.last_error().empty() ? "editor rejected mapped selection" : editor.last_error()
        });
    }

    return DocumentEditTransactionResult{
        actual_version,
        editor.generation(),
        true,
        prep->applied_edits,
        editor.anchor(),
        editor.caret()
    };
}

std::expected<DocumentEditTransactionResult, DocumentEditError>
apply_line_edits(TextEditorState& editor,
                 std::uint64_t expected_version,
                 std::span<const LineSourceEdit> edits,
                 const DocumentEditOptions& options) {
    const std::uint64_t actual_version = editor.generation();
    if (editor.read_only()) {
        return std::unexpected(DocumentEditError{
            DocumentEditStatus::read_only,
            0,
            expected_version,
            actual_version,
            "text editor is read-only"
        });
    }
    if (editor.composing()) {
        return std::unexpected(DocumentEditError{
            DocumentEditStatus::active_composition,
            0,
            expected_version,
            actual_version,
            "cannot apply document edits while IME composition is active"
        });
    }
    if (expected_version != actual_version) {
        return std::unexpected(make_stale_error(expected_version, actual_version));
    }

    auto resolved = resolve_line_edits(editor.buffer(), edits);
    if (!resolved) {
        auto err = std::move(resolved.error());
        err.expected_version = expected_version;
        err.actual_version = actual_version;
        return std::unexpected(std::move(err));
    }
    return apply_text_edits(editor, expected_version, *resolved, options);
}

TextDocument::TextDocument(std::size_t max_bytes,
                           std::size_t undo_entries,
                           std::size_t undo_bytes)
    : buffer_(max_bytes, undo_entries, undo_bytes),
      undo_entries_(undo_entries),
      undo_bytes_(undo_bytes) {}

TextBuffer::Status TextDocument::set_text(std::string_view value, TextBuffer::NewlineMode mode) {
    const auto status = buffer_.set_text(value, mode);
    if (status == TextBuffer::Status::ok) {
        undo_history_.clear();
        redo_history_.clear();
        history_bytes_ = 0;
        ++version_;
    }
    return status;
}

TextBuffer::Status TextDocument::set_selection(std::size_t anchor, std::size_t caret) noexcept {
    return buffer_.set_selection(anchor, caret);
}

TextBuffer::Status TextDocument::set_grapheme_selection(std::size_t anchor, std::size_t caret) noexcept {
    return buffer_.set_grapheme_selection(anchor, caret);
}

TextBuffer::Status TextDocument::insert(std::string_view value) {
    return replace_selection(value);
}

TextBuffer::Status TextDocument::replace_selection(std::string_view value) {
    const std::size_t before_bytes = buffer_.text().size();
    const std::size_t before_anchor = buffer_.anchor();
    const std::size_t before_caret = buffer_.caret();
    const auto status = buffer_.replace_selection(value);
    if (status == TextBuffer::Status::ok) {
        record_history(
            before_bytes,
            before_anchor,
            before_caret,
            buffer_.text().size(),
            buffer_.anchor(),
            buffer_.caret());
        ++version_;
    }
    return status;
}

bool TextDocument::erase_selection() {
    if (read_only_ || !buffer_.has_selection()) {
        return false;
    }
    return replace_selection({}) == TextBuffer::Status::ok;
}

bool TextDocument::backspace() {
    if (read_only_) {
        return false;
    }
    const std::size_t before_bytes = buffer_.text().size();
    const std::size_t before_anchor = buffer_.anchor();
    const std::size_t before_caret = buffer_.caret();
    if (!buffer_.backspace()) {
        return false;
    }
    record_history(
        before_bytes,
        before_anchor,
        before_caret,
        buffer_.text().size(),
        buffer_.anchor(),
        buffer_.caret());
    ++version_;
    return true;
}

bool TextDocument::erase_forward() {
    if (read_only_) {
        return false;
    }
    const std::size_t before_bytes = buffer_.text().size();
    const std::size_t before_anchor = buffer_.anchor();
    const std::size_t before_caret = buffer_.caret();
    if (!buffer_.erase_forward()) {
        return false;
    }
    record_history(
        before_bytes,
        before_anchor,
        before_caret,
        buffer_.text().size(),
        buffer_.anchor(),
        buffer_.caret());
    ++version_;
    return true;
}

std::expected<DocumentEditTransactionResult, DocumentEditError>
TextDocument::apply_edits(std::uint64_t expected_version,
                          std::span<const SourceEdit> edits,
                          const DocumentEditOptions& options) {
    if (read_only_) {
        return std::unexpected(DocumentEditError{
            DocumentEditStatus::read_only,
            0,
            expected_version,
            version_,
            "document is read-only"
        });
    }

    const std::size_t before_bytes = buffer_.text().size();
    const std::size_t before_anchor = buffer_.anchor();
    const std::size_t before_caret = buffer_.caret();

    auto res = apply_text_edits(buffer_, version_, expected_version, edits, options);
    if (!res) {
        return std::unexpected(std::move(res.error()));
    }
    if (res->changed) {
        record_history(
            before_bytes,
            before_anchor,
            before_caret,
            buffer_.text().size(),
            res->anchor,
            res->caret);
    }
    return res;
}

std::expected<DocumentEditTransactionResult, DocumentEditError>
TextDocument::apply_line_edits(std::uint64_t expected_version,
                               std::span<const LineSourceEdit> edits,
                               const DocumentEditOptions& options) {
    if (read_only_) {
        return std::unexpected(DocumentEditError{
            DocumentEditStatus::read_only,
            0,
            expected_version,
            version_,
            "document is read-only"
        });
    }
    if (expected_version != version_) {
        return std::unexpected(make_stale_error(expected_version, version_));
    }
    auto resolved = resolve_line_edits(buffer_, edits);
    if (!resolved) {
        auto err = std::move(resolved.error());
        err.expected_version = expected_version;
        err.actual_version = version_;
        return std::unexpected(std::move(err));
    }
    return apply_edits(expected_version, *resolved, options);
}

bool TextDocument::undo() {
    if (read_only_ || !buffer_.undo()) {
        return false;
    }
    if (!undo_history_.empty()) {
        auto item = std::move(undo_history_.back());
        undo_history_.pop_back();
        history_bytes_ -= item.cost;
        (void)buffer_.set_selection(item.before_anchor, item.before_caret);
        if (item.cost <= undo_bytes_ && undo_entries_ > 0) {
            while (!redo_history_.empty() &&
                   (redo_history_.size() >= undo_entries_ || history_bytes_ > undo_bytes_ - item.cost)) {
                history_bytes_ -= redo_history_.front().cost;
                redo_history_.erase(redo_history_.begin());
            }
            history_bytes_ += item.cost;
            redo_history_.push_back(std::move(item));
        }
    }
    if (!buffer_.can_undo()) {
        undo_history_.clear();
    }
    ++version_;
    return true;
}

bool TextDocument::redo() {
    if (read_only_ || !buffer_.redo()) {
        return false;
    }
    if (!redo_history_.empty()) {
        auto item = std::move(redo_history_.back());
        redo_history_.pop_back();
        history_bytes_ -= item.cost;
        (void)buffer_.set_selection(item.after_anchor, item.after_caret);
        if (item.cost <= undo_bytes_ && undo_entries_ > 0) {
            while (!undo_history_.empty() &&
                   (undo_history_.size() >= undo_entries_ || history_bytes_ > undo_bytes_ - item.cost)) {
                history_bytes_ -= undo_history_.front().cost;
                undo_history_.erase(undo_history_.begin());
            }
            history_bytes_ += item.cost;
            undo_history_.push_back(std::move(item));
        }
    }
    if (!buffer_.can_redo()) {
        redo_history_.clear();
    }
    ++version_;
    return true;
}

void TextDocument::clear_history() noexcept {
    buffer_.clear_history();
    undo_history_.clear();
    redo_history_.clear();
    history_bytes_ = 0;
}

void TextDocument::record_history(std::size_t before_bytes,
                                  std::size_t before_anchor,
                                  std::size_t before_caret,
                                  std::size_t after_bytes,
                                  std::size_t after_anchor,
                                  std::size_t after_caret) {
    redo_history_.clear();
    const std::size_t n = before_bytes + after_bytes;
    if (!undo_entries_ || n > undo_bytes_) {
        undo_history_.clear();
        redo_history_.clear();
        history_bytes_ = 0;
        return;
    }
    while (!undo_history_.empty() &&
           (undo_history_.size() >= undo_entries_ || history_bytes_ > undo_bytes_ - n)) {
        history_bytes_ -= undo_history_.front().cost;
        undo_history_.erase(undo_history_.begin());
    }
    history_bytes_ += n;
    undo_history_.push_back(HistoryEntry{
        before_anchor,
        before_caret,
        after_anchor,
        after_caret,
        n
    });
}

} // namespace cx::gpui
