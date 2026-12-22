#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "stream.hpp"
#include <cstdint>
#include <limits>

namespace cx::io {
struct TransferOptions {
    std::optional<std::uint64_t> limit = std::nullopt;
    std::optional<std::uint64_t> exact = std::nullopt;
};

enum class TransferCompletion { eof, limit, exact };
struct TransferReport {
    std::uint64_t consumed;
    std::uint64_t accepted;
    TransferCompletion completion;
};
enum class CopyFailure {
    invalid_options,
    empty_scratch,
    end_of_stream,
    no_progress,
    reader_error,
    writer_error,
    invalid_read_count,
    invalid_write_count,
    count_overflow,
};
template <class RE, class WE> struct CopyError {
    CopyFailure reason;
    std::uint64_t consumed;
    std::uint64_t accepted;
    std::optional<RE> readerCause;
    std::optional<WE> writerCause;
    bool progressKnown;
    // Current scratch bytes not confirmed accepted. No tail is owned or retained
    // by this helper after return; this count is not an automatic resume token.
    std::size_t pending;
};

namespace detail {
[[nodiscard]] constexpr bool transfer_count_fits(std::uint64_t current,
                                                std::size_t count) noexcept {
    return std::cmp_less_equal(count, std::numeric_limits<std::uint64_t>::max() - current);
}
[[nodiscard]] constexpr std::size_t transfer_request_size(std::size_t capacity,
                                                         std::uint64_t remaining) noexcept {
    return std::cmp_greater(capacity, remaining) ? static_cast<std::size_t>(remaining) : capacity;
}
} // namespace detail

// Same zero-progress-on-error endpoint contract as stream.hpp. Scratch is
// exclusively borrowed until return; it must not alias data retained by either
// endpoint. Endpoints must respect each supplied span and must not retain its
// borrowed bytes after the individual call returns.
// No hidden buffer allocation, close, flush, retry or restoration is performed.
template <class Reader, class Writer>
    requires std::same_as<detail::read_result<Reader>,
                          Result<Read, typename detail::read_result<Reader>::error_type>> &&
             std::same_as<detail::write_result<Writer>,
                          Result<std::size_t, typename detail::write_result<Writer>::error_type>>
[[nodiscard]] constexpr auto transfer(Reader &reader, Writer &writer, MutableBytes scratch,
                                      TransferOptions options = {})
    -> Result<TransferReport,
              CopyError<typename detail::read_result<Reader>::error_type,
                        typename detail::write_result<Writer>::error_type>> {
    using RE = typename detail::read_result<Reader>::error_type;
    using WE = typename detail::write_result<Writer>::error_type;
    using Error = CopyError<RE, WE>;
    std::uint64_t consumed = 0, accepted = 0;
    if (options.limit && options.exact)
        return std::unexpected(Error{CopyFailure::invalid_options, 0, 0,
                                     std::nullopt, std::nullopt, true, 0});
    const auto ceiling = options.exact ? options.exact : options.limit;
    const auto bounded_completion = options.exact ? TransferCompletion::exact
                                                 : TransferCompletion::limit;
    if (ceiling && *ceiling == 0)
        return TransferReport{0, 0, bounded_completion};
    if (scratch.empty())
        return std::unexpected(Error{CopyFailure::empty_scratch, 0, 0,
                                     std::nullopt, std::nullopt, true, 0});
    while (true) {
        auto remaining = std::numeric_limits<std::uint64_t>::max() - consumed;
        if (remaining == 0)
            return std::unexpected(Error{CopyFailure::count_overflow, consumed, accepted,
                                         std::nullopt, std::nullopt, true, 0});
        if (ceiling && *ceiling - consumed < remaining)
            remaining = *ceiling - consumed;
        const auto requested = detail::transfer_request_size(scratch.size(), remaining);
        auto input = reader.read_some(scratch.first(requested));
        if (!input)
            return std::unexpected(Error{
                CopyFailure::reader_error, consumed, accepted,
                std::optional<RE>(std::in_place, std::move(input.error())), std::nullopt, true, 0});
        if (input->count > requested)
            return std::unexpected(Error{CopyFailure::invalid_read_count, consumed, accepted,
                                         std::nullopt, std::nullopt, false, 0});
        if (!detail::transfer_count_fits(consumed, input->count))
            return std::unexpected(Error{CopyFailure::count_overflow, consumed, accepted,
                                         std::nullopt, std::nullopt, false, 0});
        consumed += static_cast<std::uint64_t>(input->count);
        std::size_t written = 0;
        while (written < input->count) {
            const auto pending = input->count - written;
            auto output = writer.write_some(scratch.subspan(written, pending));
            if (!output)
                return std::unexpected(Error{
                    CopyFailure::writer_error, consumed, accepted, std::nullopt,
                    std::optional<WE>(std::in_place, std::move(output.error())), true, pending});
            if (*output > pending)
                return std::unexpected(Error{CopyFailure::invalid_write_count, consumed, accepted,
                                             std::nullopt, std::nullopt, false, pending});
            if (!detail::transfer_count_fits(accepted, *output))
                return std::unexpected(Error{CopyFailure::count_overflow, consumed, accepted,
                                             std::nullopt, std::nullopt, false, pending});
            if (*output == 0)
                return std::unexpected(Error{CopyFailure::no_progress, consumed, accepted,
                                             std::nullopt, std::nullopt, true, pending});
            accepted += static_cast<std::uint64_t>(*output);
            written += *output;
        }
        // Bounds take precedence when the last block also carries EOF.
        if (ceiling && consumed == *ceiling)
            return TransferReport{consumed, accepted, bounded_completion};
        if (input->eof) {
            if (options.exact)
                return std::unexpected(Error{CopyFailure::end_of_stream, consumed, accepted,
                                             std::nullopt, std::nullopt, true, 0});
            return TransferReport{consumed, accepted, TransferCompletion::eof};
        }
        if (input->count == 0)
            return std::unexpected(Error{CopyFailure::no_progress, consumed, accepted,
                                         std::nullopt, std::nullopt, true, 0});
    }
}
} // namespace cx::io
