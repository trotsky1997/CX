#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_CORE_BUILDING_MODULE
#include "line_reader.hpp"
#include "owned_text_slice.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <utility>
#endif

namespace cx::io {

struct OwnedLineStreamOptions {
    LineReaderOptions line{};
    // Maximum number of confirmed source bytes; no reads beyond the budget.
    std::size_t max_source_bytes = static_cast<std::size_t>(-1);
    bool allow_final_incomplete_line = true;
};

enum class OwnedLineStreamFailure : std::uint8_t {
    byte_budget_exceeded,
    cancelled,
    line_reader_error,
};

template <class E> struct OwnedLineStreamError {
    OwnedLineStreamFailure reason;
    std::size_t source_offset;
    std::size_t line_number;
    std::optional<LineError<E>> line_error;
};

struct OwnedLine {
    std::size_t source_offset;
    std::size_t line_number;
    OwnedTextSlice text;
    bool terminated;
};

// Synchronous owning line stream over a borrowed Reader. Source offsets are
// absolute byte offsets of each line's first source byte. LF is included in
// the byte budget; stripped CR is included as well. Cancellation is observed
// between Reader calls and before returning a buffered line. Because Reader
// calls are synchronous, request_stop() cannot interrupt a read already in
// progress. The stream owns returned text independently of Reader and itself.
template <class Reader>
    requires std::same_as<detail::read_result<Reader>,
                          Result<Read, typename detail::read_result<Reader>::error_type>>
class OwnedLineStream {
    using E = typename detail::read_result<Reader>::error_type;
    Reader *reader_;
    OwnedLineStreamOptions options_;
    Buffer scratch_;
    Buffer pending_;
    std::size_t pos_ = 0;
    std::size_t end_ = 0;
    std::size_t confirmed_ = 0;
    std::size_t line_offset_ = 0;
    std::size_t line_number_ = 1;
    bool eof_ = false;
    bool terminal_ = false;
    std::stop_token stop_;

    [[nodiscard]] OwnedLineStreamError<E> failure(
        OwnedLineStreamFailure why, std::optional<LineError<E>> detail = {}) const {
        return {why, line_offset_, line_number_, std::move(detail)};
    }

    [[nodiscard]] Result<std::optional<OwnedLine>, OwnedLineStreamError<E>> emit(
        std::size_t text_size, bool terminated) {
        auto text = Text::from_utf8(pending_.bytes().first(text_size));
        if (!text) {
            LineError<E> error{LineFailure::invalid_utf8, confirmed_, line_number_,
                               std::nullopt, true, text.error().byte_offset()};
            terminal_ = true;
            return std::unexpected(failure(OwnedLineStreamFailure::line_reader_error,
                                           std::move(error)));
        }
        OwnedLine line{line_offset_, line_number_,
                       OwnedTextSlice::from_text(std::move(*text)), terminated};
        pending_.clear();
        line_offset_ = confirmed_ - (end_ - pos_);
        if (terminated && line_number_ != static_cast<std::size_t>(-1)) ++line_number_;
        return std::optional<OwnedLine>(std::in_place, std::move(line));
    }

  public:
    explicit OwnedLineStream(Reader &reader, OwnedLineStreamOptions options = {},
                             std::stop_token stop = {})
        : reader_(&reader), options_(options),
          scratch_(Buffer::with_size(options.line.buffer_bytes)), stop_(stop) {
        pending_.reserve(options.line.max_line_bytes < options.line.buffer_bytes
                             ? options.line.max_line_bytes : options.line.buffer_bytes);
    }
    OwnedLineStream(Reader &&, OwnedLineStreamOptions = {}, std::stop_token = {}) = delete;
    OwnedLineStream(const OwnedLineStream &) = delete;
    OwnedLineStream &operator=(const OwnedLineStream &) = delete;

    [[nodiscard]] Result<std::optional<OwnedLine>, OwnedLineStreamError<E>> next() & {
        if (terminal_)
            return std::unexpected(failure(OwnedLineStreamFailure::line_reader_error));
        for (;;) {
            if (stop_.stop_requested()) {
                terminal_ = true;
                return std::unexpected(failure(OwnedLineStreamFailure::cancelled));
            }
            if (pos_ == end_ && !eof_) {
                if (options_.line.buffer_bytes == 0) {
                    terminal_ = true;
                    return std::unexpected(failure(OwnedLineStreamFailure::line_reader_error,
                        LineError<E>{LineFailure::empty_buffer, confirmed_, line_number_,
                                     std::nullopt, true, std::nullopt}));
                }
                if (confirmed_ >= options_.max_source_bytes) {
                    terminal_ = true;
                    return std::unexpected(failure(OwnedLineStreamFailure::byte_budget_exceeded));
                }
                const auto remaining = options_.max_source_bytes - confirmed_;
                const auto request = scratch_.size() < remaining ? scratch_.size() : remaining;
                auto step = reader_->read_some(scratch_.bytes().first(request));
                if (!step) {
                    terminal_ = true;
                    return std::unexpected(failure(OwnedLineStreamFailure::line_reader_error,
                        LineError<E>{LineFailure::reader_error, confirmed_, line_number_,
                                     std::optional<E>(std::in_place, std::move(step.error())),
                                     true, std::nullopt}));
                }
                if (step->count > request) {
                    terminal_ = true;
                    return std::unexpected(failure(OwnedLineStreamFailure::line_reader_error,
                        LineError<E>{LineFailure::invalid_count, confirmed_, line_number_,
                                     std::nullopt, false, std::nullopt}));
                }
                if (step->count > static_cast<std::size_t>(-1) - confirmed_) {
                    terminal_ = true;
                    return std::unexpected(failure(OwnedLineStreamFailure::line_reader_error,
                        LineError<E>{LineFailure::counter_overflow, confirmed_, line_number_,
                                     std::nullopt, true, std::nullopt}));
                }
                confirmed_ += step->count;
                pos_ = 0;
                end_ = step->count;
                eof_ = step->eof;
                // A synchronous reader may request cancellation during a
                // successful read, including a final LF-only or EOF chunk.
                // Do not emit a newly buffered line after observing the stop.
                if (stop_.stop_requested()) {
                    terminal_ = true;
                    return std::unexpected(failure(OwnedLineStreamFailure::cancelled));
                }
                if (step->count == 0 && !step->eof) {
                    terminal_ = true;
                    return std::unexpected(failure(OwnedLineStreamFailure::line_reader_error,
                        LineError<E>{LineFailure::no_progress, confirmed_, line_number_,
                                     std::nullopt, true, std::nullopt}));
                }
            }
            if (pos_ == end_) {
                if (pending_.empty()) return std::optional<OwnedLine>{};
                if (!options_.allow_final_incomplete_line) {
                    pending_.clear();
                    return std::optional<OwnedLine>{};
                }
                return emit(pending_.size(), false);
            }
            const std::byte byte = scratch_.bytes()[pos_++];
            if (byte == std::byte{0x0A}) {
                if (pending_.size() >= options_.line.max_line_bytes) {
                    terminal_ = true;
                    return std::unexpected(failure(OwnedLineStreamFailure::line_reader_error,
                        LineError<E>{LineFailure::line_too_long, confirmed_, line_number_,
                                     std::nullopt, true, std::nullopt}));
                }
                std::size_t size = pending_.size();
                if (options_.line.strip_cr_before_lf && size &&
                    pending_.bytes()[size - 1] == std::byte{0x0D}) --size;
                return emit(size, true);
            }
            if (pending_.size() >= options_.line.max_line_bytes) {
                terminal_ = true;
                return std::unexpected(failure(OwnedLineStreamFailure::line_reader_error,
                    LineError<E>{LineFailure::line_too_long, confirmed_, line_number_,
                                 std::nullopt, true, std::nullopt}));
            }
            const auto old = pending_.size();
            pending_.resize(old + 1);
            pending_.bytes()[old] = byte;
        }
    }
    void next() && = delete;
};

} // namespace cx::io
