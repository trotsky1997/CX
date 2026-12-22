#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "text.hpp"
#include <concepts>
#include <optional>
#include <utility>

namespace cx::io {

struct Read {
    std::size_t count;
    bool eof;
};

enum class TransferFailure {
    end_of_stream,
    no_progress,
    operation_error,
    invalid_count,
};

template <class E> struct TransferError {
    TransferFailure reason;
    // Confirmed prefix read into / accepted from this request, not a retry offset.
    std::size_t transferred;
    std::optional<E> cause;
    // False for an invalid count: the last operation's effects are unknown.
    // transferred remains the previously confirmed lower bound.
    bool progressKnown;
};

namespace detail {
template <class R>
using read_result = decltype(std::declval<R &>().read_some(std::declval<MutableBytes>()));
template <class W>
using write_result = decltype(std::declval<W &>().write_some(std::declval<Bytes>()));
} // namespace detail

// Endpoint contract: success counts only initialized/accepted prefix bytes and
// never exceeds the supplied span. An error means zero progress in that call.
// Endpoints that report a partial transfer with an error need an explicit adapter;
// this protocol does not infer those unreported effects or promise safe retry.
// Calls borrow the endpoint/span until return and never close or store them.
template <class Reader>
    requires std::same_as<detail::read_result<Reader>,
                          Result<Read, typename detail::read_result<Reader>::error_type>>
[[nodiscard]] constexpr auto read_exact(Reader &reader, MutableBytes destination)
    -> Result<std::size_t, TransferError<typename detail::read_result<Reader>::error_type>> {
    using E = typename detail::read_result<Reader>::error_type;
    std::size_t done = 0;
    while (done < destination.size()) {
        const std::size_t remaining = destination.size() - done;
        auto step = reader.read_some(destination.subspan(done));
        if (!step)
            return std::unexpected(TransferError<E>{
                TransferFailure::operation_error, done,
                std::optional<E>(std::in_place, std::move(step.error())), true});
        if (step->count > remaining)
            return std::unexpected(TransferError<E>{
                TransferFailure::invalid_count, done, std::nullopt, false});
        done += step->count; // bounded by remaining, so cannot overflow size().
        if (done == destination.size())
            return done; // An exactly satisfying final block may also carry EOF.
        if (step->eof)
            return std::unexpected(TransferError<E>{
                TransferFailure::end_of_stream, done, std::nullopt, true});
        if (step->count == 0)
            return std::unexpected(TransferError<E>{
                TransferFailure::no_progress, done, std::nullopt, true});
    }
    return done; // Empty request: do not probe the endpoint or infer EOF.
}

template <class Writer>
    requires std::same_as<detail::write_result<Writer>,
                          Result<std::size_t, typename detail::write_result<Writer>::error_type>>
[[nodiscard]] constexpr auto write_all(Writer &writer, Bytes source)
    -> Result<std::size_t, TransferError<typename detail::write_result<Writer>::error_type>> {
    using E = typename detail::write_result<Writer>::error_type;
    std::size_t done = 0;
    while (done < source.size()) {
        const std::size_t remaining = source.size() - done;
        auto step = writer.write_some(source.subspan(done));
        if (!step)
            return std::unexpected(TransferError<E>{
                TransferFailure::operation_error, done,
                std::optional<E>(std::in_place, std::move(step.error())), true});
        if (*step > remaining)
            return std::unexpected(TransferError<E>{
                TransferFailure::invalid_count, done, std::nullopt, false});
        done += *step;
        if (*step == 0)
            return std::unexpected(TransferError<E>{
                TransferFailure::no_progress, done, std::nullopt, true});
    }
    return done;
}
} // namespace cx::io
