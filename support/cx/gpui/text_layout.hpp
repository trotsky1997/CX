#pragma once

#include "grapheme_text.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <vector>

namespace cx::gpui {

// Monospace layout in Core's supported grapheme/terminal-cell subset. This is
// not proportional font shaping or a complete Unicode grapheme implementation.
class TextLayout {
public:
    struct Row {
        std::size_t byte_begin{}; // inclusive
        std::size_t byte_end{};   // exclusive; excludes newline bytes
        std::size_t source_line{};
        std::size_t cells{};
        bool hard_break{};
    };

    struct Position {
        std::size_t byte_offset{};
        std::size_t row{};
        std::size_t column{};
    };

    explicit TextLayout(std::string_view text,
                        std::size_t wrap_columns = 0,
                        std::size_t tab_width = 4)
        : text_(text),graphemes_(text), wrap_columns_(wrap_columns), tab_width_(std::max<std::size_t>(1, tab_width)) {
        build();
    }

    [[nodiscard]] std::string_view text() const noexcept { return text_; }
    [[nodiscard]] const std::vector<Row>& rows() const noexcept { return rows_; }
    [[nodiscard]] std::size_t wrap_columns() const noexcept { return wrap_columns_; }
    [[nodiscard]] std::size_t tab_width() const noexcept { return tab_width_; }

    // Offsets inside a supported cluster round down to its start. Newline
    // bytes (including the LF half of CRLF) map to the preceding row's end.
    [[nodiscard]] Position byte_to_position(std::size_t offset) const noexcept {
        offset = clamp_boundary(std::min(offset, text_.size()));
        for (std::size_t r = 0; r < rows_.size(); ++r) {
            const Row& row = rows_[r];
            if (offset < row.byte_end || (offset==row.byte_end && (row.hard_break || r+1==rows_.size())))
                return {offset, r, cells_before(row, offset)};
            if (row.hard_break && offset < next_row_begin(r)) return {row.byte_end, r, row.cells};
        }
        const std::size_t r = rows_.empty() ? 0 : rows_.size() - 1;
        return {text_.size(), r, rows_.empty() ? 0 : rows_[r].cells};
    }

    // Columns inside a tab expansion map to the tab's leading byte boundary.
    // Ties between adjacent glyphs choose the boundary to the left.
    [[nodiscard]] std::size_t position_to_byte(std::size_t row_index, std::size_t column) const noexcept {
        if (rows_.empty()) return 0;
        row_index = std::min(row_index, rows_.size() - 1);
        const Row& row = rows_[row_index];
        std::size_t byte = row.byte_begin, cell = 0;
        while (byte < row.byte_end) {
            const auto cluster=graphemes_.at_boundary(byte);
            const std::size_t advance = text_[byte] == '\t' ? tab_width_ - (cell % tab_width_) : cluster.cells;
            if (column < cell + advance) return byte;
            cell += advance;
            byte = cluster.end;
            if (column == cell) return byte;
        }
        return row.byte_end;
    }

private:
    static bool decode(std::string_view s, std::size_t i, std::size_t& width) noexcept {
        const auto b0 = static_cast<unsigned char>(s[i]);
        if (b0 <= 0x7f) { width = 1; return true; }
        if (b0 >= 0xc2 && b0 <= 0xdf) width = 2;
        else if (b0 >= 0xe0 && b0 <= 0xef) width = 3;
        else if (b0 >= 0xf0 && b0 <= 0xf4) width = 4;
        else return false;
        if (i + width > s.size()) return false;
        for (std::size_t j = 1; j < width; ++j)
            if ((static_cast<unsigned char>(s[i + j]) & 0xc0) != 0x80) return false;
        const auto b1 = static_cast<unsigned char>(s[i + 1]);
        return !((b0 == 0xe0 && b1 < 0xa0) || (b0 == 0xed && b1 >= 0xa0) ||
                 (b0 == 0xf0 && b1 < 0x90) || (b0 == 0xf4 && b1 >= 0x90));
    }
    std::size_t clamp_boundary(std::size_t p) const noexcept {
        return graphemes_.floor(p);
    }
    std::size_t cells_before(const Row& row, std::size_t end) const noexcept {
        std::size_t cell = 0;
        for (std::size_t i = row.byte_begin; i < end;) {
            const auto cluster=graphemes_.at_boundary(i);
            cell += text_[i] == '\t' ? tab_width_ - (cell % tab_width_) : cluster.cells;
            i=cluster.end;
        }
        return cell;
    }
    std::size_t next_row_begin(std::size_t r) const noexcept {
        return r + 1 < rows_.size() ? rows_[r + 1].byte_begin : text_.size();
    }
    void add_row(std::size_t begin, std::size_t end, std::size_t line,
                 std::size_t cells, bool hard) {
        rows_.push_back({begin, end, line, cells, hard});
    }
    void build() {
        std::size_t line = 0, begin = 0, cell = 0;
        for (std::size_t i = 0; i < text_.size();) {
            if (text_[i] == '\r' || text_[i] == '\n') {
                add_row(begin, i, line, cell, true);
                if (text_[i] == '\r' && i + 1 < text_.size() && text_[i + 1] == '\n') i += 2;
                else ++i;
                begin = i; cell = 0; ++line;
                continue;
            }
            const auto cluster=graphemes_.at_boundary(i);
            const std::size_t advance = text_[i] == '\t' ? tab_width_ - (cell % tab_width_) : cluster.cells;
            if (wrap_columns_ && cell && cell + advance > wrap_columns_) {
                add_row(begin, i, line, cell, false);
                begin = i; cell = 0;
                continue;
            }
            cell += advance;
            i = cluster.end;
            if (wrap_columns_ && cell >= wrap_columns_ && i < text_.size() &&
                text_[i] != '\r' && text_[i] != '\n') {
                add_row(begin, i, line, cell, false);
                begin = i; cell = 0;
            }
        }
        add_row(begin, text_.size(), line, cell, false);
    }

    std::string_view text_;
    GraphemeText graphemes_;
    std::size_t wrap_columns_{};
    std::size_t tab_width_{};
    std::vector<Row> rows_;
};

} // namespace cx::gpui
