#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "transfer.hpp"
#include <optional>
#include <algorithm>
#include <span>
#include <utility>
#include <vector>

namespace cx::io {

struct TeeReport {
    std::uint64_t consumed;
    std::vector<std::uint64_t> committed;
    TransferCompletion completion;
};

template <class RE, class WE> struct TeeError {
    CopyFailure reason;
    std::uint64_t consumed;
    std::vector<std::uint64_t> committed;
    std::optional<std::size_t> destination;
    std::optional<RE> readerCause;
    std::optional<WE> writerCause;
    bool progressKnown;
};

namespace detail {
// Tracks a single retained block and absolute confirmed offsets.
class TeeState {
    std::uint64_t consumed_ = 0;
    std::vector<std::uint64_t> committed_;
    std::size_t block_size_ = 0;

  public:
    explicit TeeState(std::size_t destinations);
    [[nodiscard]] std::uint64_t consumed() const noexcept;
    [[nodiscard]] std::span<const std::uint64_t> committed() const noexcept;
    void retain(std::size_t count) noexcept;
    [[nodiscard]] std::size_t offset(std::size_t destination) const noexcept;
    void accept(std::size_t destination, std::size_t count) noexcept;
    void release() noexcept;
};
inline TeeState::TeeState(std::size_t destinations) : committed_(destinations, 0) {}

inline std::uint64_t TeeState::consumed() const noexcept { return consumed_; }

inline std::span<const std::uint64_t> TeeState::committed() const noexcept { return committed_; }

// Called only with no active block and a count that fits the remaining range.
inline void TeeState::retain(std::size_t count) noexcept {
    consumed_ += static_cast<std::uint64_t>(count);
    block_size_ = count;
}

// All destinations start a block at its absolute beginning.
inline std::size_t TeeState::offset(std::size_t destination) const noexcept {
    const auto start = consumed_ - static_cast<std::uint64_t>(block_size_);
    return static_cast<std::size_t>(committed_[destination] - start);
}

// The caller bounds count by the uncommitted portion of the active block.
inline void TeeState::accept(std::size_t destination, std::size_t count) noexcept {
    committed_[destination] += static_cast<std::uint64_t>(count);
}

// Release only after every destination has accepted the entire block.
inline void TeeState::release() noexcept { block_size_ = 0; }
} // namespace detail

// Endpoints and scratch remain borrowed for the lifetime of the session.
// Scratch must not alias endpoint storage or be modified by the caller.
// Each endpoint follows stream.hpp's zero-progress-on-error contract.
// A writer's confirmed acceptance does not imply a flush or durability.
// Each destination must represent an independent output position.
template <class Reader, class Writer>
    requires std::same_as<detail::read_result<Reader>,
                          Result<Read, typename detail::read_result<Reader>::error_type>> &&
             std::same_as<detail::write_result<Writer>,
                          Result<std::size_t, typename detail::write_result<Writer>::error_type>>
class TransferTee {
  public:
    using ReaderError = typename detail::read_result<Reader>::error_type;
    using WriterError = typename detail::write_result<Writer>::error_type;
    using Error = TeeError<ReaderError, WriterError>;
    using Status = Result<TeeReport, Error>;

  private:
    Reader &reader_;
    std::vector<Writer *> writers_;
    MutableBytes scratch_;
    TransferOptions options_;
    detail::TeeState state_;
    std::size_t block_size_ = 0;
    std::size_t destination_ = 0;
    bool eof_seen_ = false;
    std::optional<CopyFailure> terminal_;
    bool terminal_known_ = true;
    std::optional<std::size_t> terminal_destination_;
    std::optional<TransferCompletion> completion_;

    [[nodiscard]] Status fail(CopyFailure reason, bool known = true,
                              std::optional<std::size_t> destination = {},
                              std::optional<ReaderError> re = {},
                              std::optional<WriterError> we = {}) {
        if (reason != CopyFailure::reader_error && reason != CopyFailure::writer_error &&
            reason != CopyFailure::no_progress) {
            terminal_ = reason;
            terminal_known_ = known;
            terminal_destination_ = destination;
        }
        const auto offsets = state_.committed();
        return std::unexpected(Error{reason, state_.consumed(),
                                     {offsets.begin(), offsets.end()}, destination,
                                     std::move(re), std::move(we), known});
    }

    [[nodiscard]] Status complete(TransferCompletion completion) {
        completion_ = completion;
        return report();
    }

    [[nodiscard]] Status report() const {
        const auto offsets = state_.committed();
        return TeeReport{state_.consumed(), {offsets.begin(), offsets.end()}, *completion_};
    }

  public:
    // The pointer list is copied. Null and duplicate writer pointers are rejected.
    TransferTee(Reader &reader, std::span<Writer *const> writers, MutableBytes scratch,
                TransferOptions options = {})
        : reader_(reader), writers_(writers.begin(), writers.end()), scratch_(scratch),
          options_(options), state_(writers.size()) {}
    TransferTee(const TransferTee &) = delete;
    TransferTee &operator=(const TransferTee &) = delete;
    TransferTee(TransferTee &&) = delete;
    TransferTee &operator=(TransferTee &&) = delete;

    [[nodiscard]] std::uint64_t consumed() const noexcept { return state_.consumed(); }
    // View remains valid until session destruction. Offsets are updated by pump.
    [[nodiscard]] std::span<const std::uint64_t> committed() const & noexcept {
        return state_.committed();
    }
    std::span<const std::uint64_t> committed() const && = delete;

    // Retry reader_error, writer_error or no_progress by calling pump again.
    // Invalid counts have unknown effects and permanently stop the session.
    [[nodiscard]] Status pump() {
        if (completion_) return report();
        if (terminal_) return fail(*terminal_, terminal_known_, terminal_destination_);
        if ((options_.limit && options_.exact) || writers_.empty())
            return fail(CopyFailure::invalid_options);
        for (std::size_t i = 0; i < writers_.size(); ++i) {
            if (!writers_[i]) return fail(CopyFailure::invalid_options, true, i);
            for (std::size_t j = 0; j < i; ++j)
                if (writers_[i] == writers_[j]) return fail(CopyFailure::invalid_options, true, i);
        }
        const auto ceiling = options_.exact ? options_.exact : options_.limit;
        const auto completion = options_.exact ? TransferCompletion::exact : TransferCompletion::limit;
        if (ceiling && *ceiling == 0) return complete(completion);
        if (scratch_.empty()) return fail(CopyFailure::empty_scratch);
        while (true) {
            // Finish the retained block at every destination before reading again.
            while (destination_ < writers_.size()) {
                const auto offset = state_.offset(destination_);
                if (offset == block_size_) {
                    ++destination_;
                    continue;
                }
                const auto remaining = block_size_ - offset;
                auto out = writers_[destination_]->write_some(
                    Bytes(scratch_).subspan(offset, remaining));
                if (!out)
                    return fail(CopyFailure::writer_error, true, destination_, {},
                                std::optional<WriterError>(std::in_place, std::move(out.error())));
                if (*out > remaining)
                    return fail(CopyFailure::invalid_write_count, false, destination_);
                if (*out == 0) return fail(CopyFailure::no_progress, true, destination_);
                // Accepted bytes cannot exceed consumed bytes, which fit in uint64_t.
                state_.accept(destination_, *out);
            }
            state_.release();
            block_size_ = destination_ = 0;
            if (ceiling && state_.consumed() == *ceiling) return complete(completion);
            if (eof_seen_) {
                if (options_.exact) return fail(CopyFailure::end_of_stream);
                return complete(TransferCompletion::eof);
            }
            auto remaining = std::numeric_limits<std::uint64_t>::max() - state_.consumed();
            if (remaining == 0) return fail(CopyFailure::count_overflow);
            if (ceiling && *ceiling - state_.consumed() < remaining)
                remaining = *ceiling - state_.consumed();
            const auto request = detail::transfer_request_size(scratch_.size(), remaining);
            auto in = reader_.read_some(scratch_.first(request));
            if (!in)
                return fail(CopyFailure::reader_error, true, {},
                            std::optional<ReaderError>(std::in_place, std::move(in.error())));
            if (in->count > request) return fail(CopyFailure::invalid_read_count, false);
            if (!detail::transfer_count_fits(state_.consumed(), in->count))
                return fail(CopyFailure::count_overflow, false);
            block_size_ = in->count;
            state_.retain(block_size_);
            eof_seen_ = in->eof;
            if (block_size_ == 0 && !eof_seen_) return fail(CopyFailure::no_progress);
        }
    }
};

} // namespace cx::io
