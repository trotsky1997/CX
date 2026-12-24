#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_CORE_BUILDING_MODULE
#include "transfer.hpp"
#include "buffer.hpp"
#include <optional>
#include <utility>
#endif

namespace cx::io {

template <class RE, class WE> struct TransferSessionError {
    CopyFailure reason;
    std::uint64_t consumed;
    std::uint64_t accepted;
    std::optional<RE> readerCause;
    std::optional<WE> writerCause;
    bool progressKnown;
    std::size_t pending;
};

template <class Reader, class Writer>
    requires std::same_as<detail::read_result<Reader>,
                          Result<Read, typename detail::read_result<Reader>::error_type>> &&
             std::same_as<detail::write_result<Writer>,
                          Result<std::size_t, typename detail::write_result<Writer>::error_type>>
class TransferSession {
  public:
    using ReaderError = typename detail::read_result<Reader>::error_type;
    using WriterError = typename detail::write_result<Writer>::error_type;
    using Error = TransferSessionError<ReaderError, WriterError>;
    using Status = Result<TransferReport, Error>;

  private:
    Reader *reader_;
    Writer *writer_;
    Buffer scratch_;
    TransferOptions options_;
    std::uint64_t consumed_ = 0, accepted_ = 0;
    std::size_t begin_ = 0, end_ = 0;
    bool eof_seen_ = false;
    std::optional<Status> final_;

    [[nodiscard]] Status fail(CopyFailure reason, std::optional<ReaderError> re = {},
                              std::optional<WriterError> we = {}, bool known = true) {
        Status s = std::unexpected(Error{reason, consumed_, accepted_, std::move(re),
                                         std::move(we), known, end_ - begin_});
        if (reason != CopyFailure::reader_error && reason != CopyFailure::writer_error)
            final_.emplace(s);
        return s;
    }
    [[nodiscard]] Status complete(TransferCompletion c) {
        final_.emplace(TransferReport{consumed_, accepted_, c});
        return *final_;
    }

  public:
    TransferSession(Reader &reader, Writer &writer, std::size_t scratch_budget,
                    TransferOptions options = {})
        : reader_(&reader), writer_(&writer), scratch_(Buffer::with_size(scratch_budget)),
          options_(options) {}
    TransferSession(const TransferSession &) = delete;
    TransferSession &operator=(const TransferSession &) = delete;
    TransferSession(TransferSession &&) = delete;
    TransferSession &operator=(TransferSession &&) = delete;

    [[nodiscard]] Bytes pending() const & noexcept {
        return Bytes(scratch_.bytes()).subspan(begin_, end_ - begin_);
    }
    Bytes pending() && = delete;
    [[nodiscard]] std::uint64_t consumed() const noexcept { return consumed_; }
    [[nodiscard]] std::uint64_t accepted() const noexcept { return accepted_; }

    [[nodiscard]] Status pump() {
        if (final_) return *final_;
        if (options_.limit && options_.exact)
            return fail(CopyFailure::invalid_options);
        const auto ceiling = options_.exact ? options_.exact : options_.limit;
        const auto completion = options_.exact ? TransferCompletion::exact : TransferCompletion::limit;
        if (ceiling && *ceiling == 0) return complete(completion);
        if (scratch_.empty()) return fail(CopyFailure::empty_scratch);
        while (true) {
            while (begin_ < end_) {
                const auto n = end_ - begin_;
                auto out = writer_->write_some(Bytes(scratch_.bytes()).subspan(begin_, n));
                if (!out) return fail(CopyFailure::writer_error, {},
                                      std::optional<WriterError>(std::in_place, std::move(out.error())));
                if (*out > n) return fail(CopyFailure::invalid_write_count, {}, {}, false);
                if (!detail::transfer_count_fits(accepted_, *out)) return fail(CopyFailure::count_overflow, {}, {}, false);
                if (*out == 0) return fail(CopyFailure::no_progress);
                accepted_ += static_cast<std::uint64_t>(*out); begin_ += *out;
            }
            begin_ = end_ = 0;
            if (ceiling && consumed_ == *ceiling) return complete(completion);
            if (eof_seen_) {
                if (options_.exact) return fail(CopyFailure::end_of_stream);
                return complete(TransferCompletion::eof);
            }
            if (consumed_ == std::numeric_limits<std::uint64_t>::max()) return fail(CopyFailure::count_overflow);
            auto remaining = std::numeric_limits<std::uint64_t>::max() - consumed_;
            if (ceiling && *ceiling - consumed_ < remaining) remaining = *ceiling - consumed_;
            const auto request = detail::transfer_request_size(scratch_.size(), remaining);
            auto in = reader_->read_some(scratch_.bytes().first(request));
            if (!in) return fail(CopyFailure::reader_error,
                                 std::optional<ReaderError>(std::in_place, std::move(in.error())));
            if (in->count > request) return fail(CopyFailure::invalid_read_count, {}, {}, false);
            if (!detail::transfer_count_fits(consumed_, in->count)) return fail(CopyFailure::count_overflow, {}, {}, false);
            consumed_ += static_cast<std::uint64_t>(in->count); end_ = in->count;
            eof_seen_ = in->eof;
            if (in->count == 0 && !in->eof) return fail(CopyFailure::no_progress);
            if (in->count == 0 && in->eof) {
                if (options_.exact) return fail(CopyFailure::end_of_stream);
                return complete(TransferCompletion::eof);
            }
            // EOF completion is decided after the retained block is fully written.
        }
    }
};
} // namespace cx::io
