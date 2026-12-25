#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "result.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {

enum class CsvErrorCode : std::uint8_t {
    unexpected_quote,
    data_after_quote,
    bare_carriage_return,
    unterminated_quote,
    byte_limit,
    row_limit,
    column_limit,
};

// offset is the zero-based byte offset in the complete input stream. For
// limit errors it identifies the first byte that could not be accepted.
struct CsvError {
    CsvErrorCode code;
    std::size_t offset;
    constexpr bool operator==(const CsvError &) const noexcept = default;
};

struct CsvLimits {
    std::size_t max_bytes = static_cast<std::size_t>(-1);
    std::size_t max_rows = static_cast<std::size_t>(-1);
    std::size_t max_columns = static_cast<std::size_t>(-1);
};

using CsvRow = std::vector<std::string>;

// Incremental RFC 4180 parser. Input records are separated by CRLF; CRLF
// inside quoted fields is retained verbatim. A final record need not have a
// terminator. Empty input has no rows; a terminator ends a record and does not
// create an additional record. Rows and fields own their bytes.
class CsvReader {
    enum class State : std::uint8_t { field_start, unquoted, quoted, quote_closed };

    CsvLimits limits_;
    State state_ = State::field_start;
    std::vector<CsvRow> rows_;
    CsvRow row_;
    std::string field_;
    std::size_t bytes_ = 0;
    std::size_t row_start_ = 0;
    bool pending_cr_ = false;
    std::optional<CsvError> failed_;

    [[nodiscard]] CsvError error(CsvErrorCode code, std::size_t at) noexcept {
        if (!failed_) failed_ = CsvError{code, at};
        return *failed_;
    }
    [[nodiscard]] CsvError add_field(std::size_t at) {
        if (row_.size() >= limits_.max_columns) return error(CsvErrorCode::column_limit, at);
        row_.push_back(std::move(field_));
        field_.clear();
        return {CsvErrorCode::byte_limit, at};
    }
    [[nodiscard]] CsvError end_row(std::size_t at) {
        if (rows_.size() >= limits_.max_rows) return error(CsvErrorCode::row_limit, at);
        if (row_.size() >= limits_.max_columns) return error(CsvErrorCode::column_limit, at);
        row_.push_back(std::move(field_));
        field_.clear();
        rows_.push_back(std::move(row_));
        row_.clear();
        state_ = State::field_start;
        row_start_ = at;
        return {CsvErrorCode::byte_limit, at};
    }
  public:
    explicit CsvReader(CsvLimits limits = {}) : limits_(limits) {}

    [[nodiscard]] Result<void, CsvError> feed(std::string_view chunk) {
        if (failed_) return std::unexpected(*failed_);
        for (char c : chunk) {
            const std::size_t at = bytes_;
            if (bytes_ >= limits_.max_bytes) return std::unexpected(error(CsvErrorCode::byte_limit, at));
            ++bytes_;
            if (pending_cr_) {
                pending_cr_ = false;
                if (c != '\n') return std::unexpected(error(CsvErrorCode::bare_carriage_return, at - 1));
                if (state_ == State::quote_closed || state_ == State::unquoted || state_ == State::field_start) {
                    (void)end_row(at + 1);
                    if (failed_) return std::unexpected(*failed_);
                    continue;
                }
            }
            if (c == '\r' && state_ != State::quoted) { pending_cr_ = true; continue; }
            if (state_ == State::quoted) {
                if (c == '"') state_ = State::quote_closed;
                else field_.push_back(c);
                continue;
            }
            if (state_ == State::quote_closed) {
                if (c == '"') { field_.push_back('"'); state_ = State::quoted; }
                else if (c == ',') {
                    (void)add_field(at);
                    if (failed_) return std::unexpected(*failed_);
                    if (row_.size() >= limits_.max_columns)
                        return std::unexpected(error(CsvErrorCode::column_limit, at));
                    state_ = State::field_start;
                }
                else return std::unexpected(error(CsvErrorCode::data_after_quote, at));
                continue;
            }
            if (c == ',') {
                (void)add_field(at);
                if (failed_) return std::unexpected(*failed_);
                if (row_.size() >= limits_.max_columns)
                    return std::unexpected(error(CsvErrorCode::column_limit, at));
                state_ = State::field_start;
            }
            else if (c == '"') {
                if (state_ != State::field_start) return std::unexpected(error(CsvErrorCode::unexpected_quote, at));
                state_ = State::quoted;
            } else if (c == '\n') return std::unexpected(error(CsvErrorCode::bare_carriage_return, at));
            else { field_.push_back(c); state_ = State::unquoted; }
        }
        return {};
    }

    [[nodiscard]] Result<std::vector<CsvRow>, CsvError> finish() {
        if (failed_) return std::unexpected(*failed_);
        if (pending_cr_) return std::unexpected(error(CsvErrorCode::bare_carriage_return, bytes_ - 1));
        if (state_ == State::quoted) return std::unexpected(error(CsvErrorCode::unterminated_quote, bytes_));
        if (bytes_ != row_start_) {
            if (rows_.size() >= limits_.max_rows) return std::unexpected(error(CsvErrorCode::row_limit, bytes_));
            if (row_.size() >= limits_.max_columns) return std::unexpected(error(CsvErrorCode::column_limit, bytes_));
            row_.push_back(std::move(field_));
            rows_.push_back(std::move(row_));
        }
        return std::move(rows_);
    }
};

// RFC 4180 encoder. Fields containing comma, quote, CR, or LF are quoted;
// embedded quotes are doubled. Output is owned and records use CRLF.
[[nodiscard]] inline std::string csv_write(const std::vector<CsvRow>& rows) {
    std::string out;
    for (std::size_t r = 0; r < rows.size(); ++r) {
        if (r) out += "\r\n";
        for (std::size_t c = 0; c < rows[r].size(); ++c) {
            if (c) out.push_back(',');
            const auto& field = rows[r][c];
            const bool quote = (rows[r].size() == 1 && field.empty()) ||
                               field.find_first_of(",\"\r\n") != std::string::npos;
            if (!quote) { out += field; continue; }
            out.push_back('"');
            for (char ch : field) { if (ch == '"') out.push_back('"'); out.push_back(ch); }
            out.push_back('"');
        }
    }
    return out;
}

} // namespace cx
