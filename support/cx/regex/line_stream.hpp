// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_REGEX_BUILDING_MODULE
#include <cx/core/utf8_lines.hpp>
#include <cx/regex.hpp>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>
#endif

namespace cx {

// A capture owns its matched text. Offsets are absolute byte offsets in the
// original stream; unmatched optional groups have matched == false.
struct RegexLineCapture {
    std::size_t begin{};
    std::size_t end{};
    bool matched{};
    std::string text;
};

// One match within a single LF/CRLF-delimited line. line_number and all byte
// offsets are zero-based. The terminator is not part of the searchable line.
struct RegexLineMatch {
    std::size_t line_number{};
    RegexLineCapture whole;
    std::vector<RegexLineCapture> groups;
};

enum class RegexLineStreamErrorCode {
    line_error,
    regex_error,
    already_finished,
};

struct RegexLineStreamError {
    RegexLineStreamErrorCode code{};
    std::optional<Utf8LineError> line_error;
    std::optional<RegexError> regex_error;
};

// Incrementally matches each complete UTF-8 line with a compiled Regex.
// Matches never cross line boundaries. Input chunks may split UTF-8 scalars
// and lines. The caller bounds retained line bytes with max_line_bytes; Regex
// also enforces its configured per-line input and output limits.
class RegexLineStream {
    Regex regex_;
    Utf8Lines lines_;
    std::size_t line_number_{};
    bool finished_{};
    std::optional<RegexLineStreamError> error_;

    [[nodiscard]] Result<std::vector<RegexLineMatch>, RegexLineStreamError>
    match_lines(std::vector<Utf8Line> lines);

  public:
    explicit RegexLineStream(Regex regex, std::size_t max_line_bytes)
        : regex_(std::move(regex)), lines_(max_line_bytes) {}

    RegexLineStream(RegexLineStream&&) noexcept = default;
    RegexLineStream& operator=(RegexLineStream&&) noexcept = default;
    RegexLineStream(const RegexLineStream&) = delete;
    RegexLineStream& operator=(const RegexLineStream&) = delete;

    [[nodiscard]] Result<std::vector<RegexLineMatch>, RegexLineStreamError>
    push(Bytes chunk);

    // Emits matches from the final unterminated non-empty line, if present.
    [[nodiscard]] Result<std::vector<RegexLineMatch>, RegexLineStreamError>
    finish();
};

} // namespace cx
