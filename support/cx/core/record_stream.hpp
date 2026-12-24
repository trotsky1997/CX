#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "stream.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <utility>

namespace cx::io {

namespace detail {
// Length of the longest proper prefix of delimiter that is also a suffix
// of delimiter.first(matched). Requires 0 < matched <= delimiter.size().
[[nodiscard]] std::size_t record_prefix_fallback(Bytes delimiter,
                                                 std::size_t matched) noexcept;
}

enum class RecordStreamFailure : std::uint8_t {
    empty_delimiter,
    empty_buffer,
    record_too_large,
    cancelled,
    reader_error,
    invalid_count,
    no_progress,
    terminated,
};

template <class E> struct RecordStreamError {
    RecordStreamFailure reason;
    std::optional<E> cause;
    // False if the endpoint reported an invalid count.
    bool progress_known;
};

struct ByteRecord {
    Bytes bytes;
    bool terminated;
};

struct RecordStreamOptions {
    // Payload bytes, excluding the delimiter. The output storage also bounds
    // the record size.
    std::size_t max_record_bytes = static_cast<std::size_t>(-1);
};

// Synchronous reader over a borrowed endpoint. The caller supplies distinct,
// non-overlapping scratch and record storage and a stable, nonempty delimiter.
// All must remain alive for the stream's lifetime. Returned bytes borrow the
// record storage and remain valid until the next next() call or modification
// of that storage. The endpoint may be read ahead by up to the scratch size.
// An error terminates the stream. Cancellation is observed between operations;
// a synchronous read already in progress cannot be interrupted.
template <class Reader>
    requires std::same_as<detail::read_result<Reader>,
                          Result<Read, typename detail::read_result<Reader>::error_type>>
class RecordStream {
    using E = typename detail::read_result<Reader>::error_type;
    using Error = RecordStreamError<E>;
    using Next = Result<std::optional<ByteRecord>, Error>;

    Reader *reader_;
    Bytes delimiter_;
    MutableBytes scratch_;
    MutableBytes record_;
    RecordStreamOptions options_;
    std::stop_token stop_;
    std::size_t pos_ = 0;
    std::size_t end_ = 0;
    std::size_t size_ = 0;
    std::size_t matched_ = 0;
    bool eof_ = false;
    bool failed_ = false;

    [[nodiscard]] Next fail(RecordStreamFailure reason,
                            std::optional<E> cause = {}, bool known = true) {
        failed_ = true;
        return std::unexpected(Error{reason, std::move(cause), known});
    }

    [[nodiscard]] bool append(Bytes bytes) {
        const std::size_t limit = options_.max_record_bytes < record_.size()
                                      ? options_.max_record_bytes : record_.size();
        if (bytes.size() > limit - size_)
            return false;
        for (std::byte b : bytes)
            record_[size_++] = b;
        return true;
    }

    [[nodiscard]] Next emit(bool terminated) {
        ByteRecord result{Bytes(record_.data(), size_), terminated};
        size_ = 0;
        matched_ = 0;
        return std::optional<ByteRecord>(result);
    }

  public:
    explicit RecordStream(Reader &reader, Bytes delimiter, MutableBytes scratch,
                          MutableBytes record, RecordStreamOptions options = {},
                          std::stop_token stop = {}) noexcept
        : reader_(&reader), delimiter_(delimiter), scratch_(scratch), record_(record),
          options_(options), stop_(stop) {}
    RecordStream(Reader &&, Bytes, MutableBytes, MutableBytes,
                 RecordStreamOptions = {}, std::stop_token = {}) = delete;
    RecordStream(const RecordStream &) = delete;
    RecordStream &operator=(const RecordStream &) = delete;

    // Delimiters are consumed and excluded from the result. A delimiter at
    // the start or immediately after another delimiter produces an empty
    // record. EOF emits a nonempty unterminated record if bytes remain.
    // An empty optional denotes EOF and can be requested repeatedly.
    [[nodiscard]] Next next() & {
        if (failed_)
            return std::unexpected(Error{RecordStreamFailure::terminated, {}, true});
        if (delimiter_.empty())
            return fail(RecordStreamFailure::empty_delimiter);
        if (scratch_.empty())
            return fail(RecordStreamFailure::empty_buffer);
        for (;;) {
            if (stop_.stop_requested())
                return fail(RecordStreamFailure::cancelled);
            if (pos_ == end_) {
                if (eof_) {
                    if (!append(delimiter_.first(matched_)))
                        return fail(RecordStreamFailure::record_too_large);
                    matched_ = 0;
                    if (size_ != 0)
                        return emit(false);
                    return std::optional<ByteRecord>{};
                }
                auto step = reader_->read_some(scratch_);
                if (!step)
                    return fail(RecordStreamFailure::reader_error,
                                std::optional<E>(std::in_place, std::move(step.error())));
                if (step->count > scratch_.size())
                    return fail(RecordStreamFailure::invalid_count, {}, false);
                if (step->count == 0 && !step->eof)
                    return fail(RecordStreamFailure::no_progress);
                pos_ = 0;
                end_ = step->count;
                eof_ = step->eof;
                continue;
            }

            const std::byte b = scratch_[pos_++];
            // A partial delimiter is held implicitly in matched_. On a
            // mismatch, release only bytes that cannot start a delimiter.
            while (matched_ != 0 && b != delimiter_[matched_]) {
                const std::size_t keep = detail::record_prefix_fallback(delimiter_, matched_);
                if (!append(delimiter_.first(matched_ - keep)))
                    return fail(RecordStreamFailure::record_too_large);
                matched_ = keep;
            }
            if (b == delimiter_[matched_]) {
                ++matched_;
                if (matched_ == delimiter_.size()) {
                    if (stop_.stop_requested())
                        return fail(RecordStreamFailure::cancelled);
                    return emit(true);
                }
            } else {
                if (!append(Bytes(&b, 1)))
                    return fail(RecordStreamFailure::record_too_large);
            }
        }
    }
};

} // namespace cx::io
