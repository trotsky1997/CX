#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "transfer.hpp"
#include <functional>
#include <optional>
#include <utility>

namespace cx::io {

struct TransferProgress {
    std::uint64_t consumed;
    std::uint64_t accepted;
};

struct TransferCancelled {
    std::uint64_t consumed;
    std::uint64_t accepted;
    // Bytes read into scratch but not confirmed accepted by the writer.
    std::size_t pending;
};

// The callback receives cumulative confirmed counts after each successful,
// nonzero write. Returning false cancels before the next endpoint operation.
// The writer must provide durable acceptance if durability is required. The
// stream contract itself confirms acceptance and does not imply a flush.
// Scratch is borrowed exclusively for the call and must not alias endpoint
// storage. On failure or cancellation, pending bytes remain in scratch until
// the caller changes it. They are not an automatic resume token.
template <class Reader, class Writer, class Callback>
    requires std::same_as<detail::read_result<Reader>,
                          Result<Read, typename detail::read_result<Reader>::error_type>> &&
             std::same_as<detail::write_result<Writer>,
                          Result<std::size_t, typename detail::write_result<Writer>::error_type>> &&
             std::invocable<Callback &, TransferProgress> &&
             std::same_as<std::invoke_result_t<Callback &, TransferProgress>, bool>
[[nodiscard]] auto transfer_with_progress(Reader &reader, Writer &writer, MutableBytes scratch,
                                          Callback &&callback, TransferOptions options = {})
    -> Result<TransferReport,
              std::variant<CopyError<typename detail::read_result<Reader>::error_type,
                                     typename detail::write_result<Writer>::error_type>,
                           TransferCancelled>> {
    using RE = typename detail::read_result<Reader>::error_type;
    using WE = typename detail::write_result<Writer>::error_type;
    using CopyErr = CopyError<RE, WE>;
    using Error = std::variant<CopyErr, TransferCancelled>;
    using Status = Result<TransferReport, Error>;
    std::uint64_t consumed = 0, accepted = 0;
    auto fail = [&](CopyFailure reason, std::size_t pending, bool known = true,
                    std::optional<RE> re = {}, std::optional<WE> we = {}) -> Status {
        return std::unexpected(Error(std::in_place_type<CopyErr>,
                                     CopyErr{reason, consumed, accepted, std::move(re),
                                             std::move(we), known, pending}));
    };
    if (options.limit && options.exact) return fail(CopyFailure::invalid_options, 0);
    const auto ceiling = options.exact ? options.exact : options.limit;
    const auto completion = options.exact ? TransferCompletion::exact : TransferCompletion::limit;
    if (ceiling && *ceiling == 0) return TransferReport{0, 0, completion};
    if (scratch.empty()) return fail(CopyFailure::empty_scratch, 0);

    while (true) {
        auto remaining = std::numeric_limits<std::uint64_t>::max() - consumed;
        if (remaining == 0) return fail(CopyFailure::count_overflow, 0);
        if (ceiling && *ceiling - consumed < remaining) remaining = *ceiling - consumed;
        const auto requested = detail::transfer_request_size(scratch.size(), remaining);
        auto input = reader.read_some(scratch.first(requested));
        if (!input)
            return fail(CopyFailure::reader_error, 0, true,
                        std::optional<RE>(std::in_place, std::move(input.error())));
        if (input->count > requested) return fail(CopyFailure::invalid_read_count, 0, false);
        if (!detail::transfer_count_fits(consumed, input->count))
            return fail(CopyFailure::count_overflow, 0, false);
        consumed += static_cast<std::uint64_t>(input->count);
        std::size_t written = 0;
        while (written < input->count) {
            const auto pending = input->count - written;
            auto output = writer.write_some(scratch.subspan(written, pending));
            if (!output)
                return fail(CopyFailure::writer_error, pending, true, {},
                            std::optional<WE>(std::in_place, std::move(output.error())));
            if (*output > pending) return fail(CopyFailure::invalid_write_count, pending, false);
            if (!detail::transfer_count_fits(accepted, *output))
                return fail(CopyFailure::count_overflow, pending, false);
            if (*output == 0) return fail(CopyFailure::no_progress, pending);
            accepted += static_cast<std::uint64_t>(*output);
            written += *output;
            if (!std::invoke(callback, TransferProgress{consumed, accepted}))
                return std::unexpected(Error(std::in_place_type<TransferCancelled>,
                                             TransferCancelled{consumed, accepted,
                                                               input->count - written}));
        }
        if (ceiling && consumed == *ceiling) return TransferReport{consumed, accepted, completion};
        if (input->eof) {
            if (options.exact) return fail(CopyFailure::end_of_stream, 0);
            return TransferReport{consumed, accepted, TransferCompletion::eof};
        }
        if (input->count == 0) return fail(CopyFailure::no_progress, 0);
    }
}
} // namespace cx::io
