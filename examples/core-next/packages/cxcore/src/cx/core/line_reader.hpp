#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_CORE_BUILDING_MODULE
#include "buffer.hpp"
#include "owned_text.hpp"
#include "stream.hpp"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#endif

namespace cx::io {

struct LineReaderOptions {
    std::size_t max_line_bytes = 64u * 1024u;
    std::size_t buffer_bytes = 4096u;
    bool strip_cr_before_lf = true;
};

enum class LineFailure : std::uint8_t {
    empty_buffer,
    line_too_long,
    no_progress,
    reader_error,
    invalid_count,
    invalid_utf8,
    counter_overflow,
};

template <class E> struct LineError {
    LineFailure reason;
    // Confirmed bytes returned by the endpoint, including retained read-ahead.
    std::size_t consumed;
    std::size_t line_number;
    std::optional<E> cause;
    bool progressKnown;
    // Byte offset within the logical line, present for invalid UTF-8.
    std::optional<std::size_t> text_byte_offset;
};

// Synchronous LF line reader. LF is a delimiter and counts toward
// max_line_bytes; a preceding CR also counts, even when stripped from the
// returned text. An unterminated final line is returned at clean EOF. A
// terminal empty EOF produces nullopt, while an empty delimited line produces
// an empty Text. Endpoint errors and malformed protocol responses are
// terminal; buffered read-ahead is not resumable after an error. The reader
// borrows Reader for this object's lifetime, owns its scratch and pending
// line, and never closes or flushes Reader. Allocation failures propagate.
template <class Reader>
    requires std::same_as<detail::read_result<Reader>,
                          Result<Read, typename detail::read_result<Reader>::error_type>>
class LineReader {
    using E = typename detail::read_result<Reader>::error_type;
    Reader *reader_;
    LineReaderOptions options_;
    Buffer scratch_;
    Buffer pending_;
    std::size_t pos_ = 0;
    std::size_t end_ = 0;
    std::size_t consumed_ = 0;
    std::size_t line_ = 1;
    bool eof_ = false;
    bool terminal_ = false;

    [[nodiscard]] LineError<E> failure(LineFailure why, std::optional<E> cause = {},
                                        bool known = true,
                                        std::optional<std::size_t> offset = {}) const {
        return {why, consumed_, line_, std::move(cause), known, offset};
    }

  public:
    explicit LineReader(Reader &reader, LineReaderOptions options = {})
        : reader_(&reader), options_(options), scratch_(Buffer::with_size(options.buffer_bytes)) {
        pending_.reserve(options.max_line_bytes < options.buffer_bytes
                             ? options.max_line_bytes : options.buffer_bytes);
    }
    LineReader(Reader &&, LineReaderOptions = {}) = delete;
    LineReader(const LineReader &) = delete;
    LineReader &operator=(const LineReader &) = delete;
    LineReader(LineReader &&) = delete;
    LineReader &operator=(LineReader &&) = delete;

    [[nodiscard]] Result<std::optional<Text>, LineError<E>> next() & {
        using Err = LineError<E>;
        if (terminal_) return std::unexpected(failure(LineFailure::reader_error));
        if (options_.buffer_bytes == 0) {
            terminal_ = true;
            return std::unexpected(failure(LineFailure::empty_buffer));
        }
        for (;;) {
            if (pos_ == end_ && !eof_) {
                auto step = reader_->read_some(scratch_.bytes());
                if (!step) {
                    terminal_ = true;
                    return std::unexpected(failure(LineFailure::reader_error,
                        std::optional<E>(std::in_place, std::move(step.error()))));
                }
                if (step->count > scratch_.size()) {
                    terminal_ = true;
                    return std::unexpected(failure(LineFailure::invalid_count, {}, false));
                }
                if (step->count > static_cast<std::size_t>(-1) - consumed_) {
                    terminal_ = true;
                    return std::unexpected(failure(LineFailure::counter_overflow));
                }
                consumed_ += step->count;
                pos_ = 0; end_ = step->count;
                if (step->eof) eof_ = true;
                if (step->count == 0 && !step->eof) {
                    terminal_ = true;
                    return std::unexpected(failure(LineFailure::no_progress));
                }
            }
            if (pos_ == end_) {
                if (pending_.empty()) return std::optional<Text>{};
                auto text = Text::from_utf8(pending_.bytes());
                if (!text) {
                    terminal_ = true;
                    return std::unexpected(failure(LineFailure::invalid_utf8, {}, true,
                                                    text.error().byte_offset()));
                }
                pending_.clear();
                if (line_ != static_cast<std::size_t>(-1)) ++line_;
                return std::optional<Text>(std::in_place, std::move(*text));
            }
            const std::byte b = scratch_.bytes()[pos_++];
            if (b == std::byte{0x0A}) {
                if (pending_.size() >= options_.max_line_bytes) {
                    terminal_ = true;
                    return std::unexpected(failure(LineFailure::line_too_long));
                }
                std::size_t text_size = pending_.size();
                if (options_.strip_cr_before_lf && text_size != 0 &&
                    pending_.bytes()[text_size - 1] == std::byte{0x0D}) --text_size;
                auto text = Text::from_utf8(pending_.bytes().first(text_size));
                if (!text) {
                    terminal_ = true;
                    return std::unexpected(failure(LineFailure::invalid_utf8, {}, true,
                                                    text.error().byte_offset()));
                }
                pending_.clear();
                if (line_ != static_cast<std::size_t>(-1)) ++line_;
                return std::optional<Text>(std::in_place, std::move(*text));
            }
            if (pending_.size() >= options_.max_line_bytes) {
                terminal_ = true;
                return std::unexpected(failure(LineFailure::line_too_long));
            }
            const auto old = pending_.size();
            pending_.resize(old + 1);
            pending_.bytes()[old] = b;
        }
    }
    void next() && = delete;
};

} // namespace cx::io
