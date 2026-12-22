#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "buffer.hpp"
#include "owned_text.hpp"
#include "stream.hpp"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace cx::io {

inline constexpr std::size_t default_read_max_bytes = std::size_t{16} * 1024u * 1024u;

struct ReadOptions {
    std::size_t max_bytes = default_read_max_bytes;
};

enum class ReadFailure : std::uint8_t {
    empty_scratch,
    limit_exceeded,
    no_progress,
    reader_error,
    invalid_count,
    invalid_utf8,
};

[[nodiscard]] constexpr std::string_view error_code(ReadFailure reason) noexcept {
    switch (reason) {
    case ReadFailure::empty_scratch:
        return "cx.io.empty_scratch";
    case ReadFailure::limit_exceeded:
        return "cx.io.limit_exceeded";
    case ReadFailure::no_progress:
        return "cx.io.no_progress";
    case ReadFailure::reader_error:
        return "cx.io.reader_error";
    case ReadFailure::invalid_count:
        return "cx.io.invalid_count";
    case ReadFailure::invalid_utf8:
        return "cx.text.invalid_utf8";
    }
    return "cx.io.unknown";
}

// Typed whole-stream read failure preserving confirmed consumed byte count,
// optional endpoint error E, progressKnown, and optional UTF-8 byte offset.
// Never echoes input bytes. Consumed count and error do not form a resumable
// token, and collected bytes are discarded rather than returned on error.
template <class E> struct ReadError {
    ReadFailure reason;
    // Confirmed source bytes consumed before failure (or previously confirmed
    // lower bound when progressKnown is false). Not a resume token.
    std::size_t consumed;
    std::optional<E> cause;
    // False for invalid_count (last read effects are unknown) or if a limit
    // probe count cannot be represented without overflow.
    bool progressKnown;
    // Exact byte offset in the complete collected stream for invalid_utf8.
    std::optional<std::size_t> utf8Offset;

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        return error_code(reason);
    }
};

namespace detail {

inline void append_read_chunk(Buffer &out, Bytes chunk, std::size_t max_bytes) {
    if (chunk.empty())
        return;
    const std::size_t old_size = out.size();
    if (chunk.size() > max_bytes - old_size)
        throw std::length_error("cx::io::read_bytes chunk exceeds max_bytes");
    const std::size_t new_size = old_size + chunk.size();
    if (new_size > out.capacity()) {
        const std::size_t cap = out.capacity();
        const std::size_t doubled =
            cap <= max_bytes / std::size_t{2} ? cap * std::size_t{2} : max_bytes;
        const std::size_t target = doubled > new_size ? doubled : new_size;
        out.reserve(target);
    }
    out.resize(new_size);
    MutableBytes dst = out.bytes().subspan(old_size, chunk.size());
    for (std::size_t i = 0; i < chunk.size(); ++i)
        dst[i] = chunk[i];
}

} // namespace detail

// Bounded synchronous whole-stream read into an owning cx::Buffer.
// Uses the existing Reader::read_some(MutableBytes) -> Result<Read, E>
// protocol and caller-supplied non-empty scratch (even when max_bytes == 0).
// Succeeds only at EOF with total bytes <= max_bytes. When max_bytes is
// reached without EOF, performs at most one 1-byte probe to distinguish exact
// EOF from overflow (consuming at most max_bytes + 1 source bytes without
// appending past max_bytes). Does not close, flush, retry, or allocate a
// hidden scratch buffer. Standard allocation failures propagate normally.
// On error, collected bytes are discarded and ReadError is not a resume token.
template <class Reader>
    requires std::same_as<detail::read_result<Reader>,
                          Result<Read, typename detail::read_result<Reader>::error_type>>
[[nodiscard]] auto read_bytes(Reader &reader, MutableBytes scratch,
                              ReadOptions options = {})
    -> Result<Buffer, ReadError<typename detail::read_result<Reader>::error_type>> {
    using E = typename detail::read_result<Reader>::error_type;
    using Error = ReadError<E>;

    if (scratch.empty())
        return std::unexpected(
            Error{ReadFailure::empty_scratch, 0, std::nullopt, true, std::nullopt});

    Buffer out;
    std::size_t collected = 0;

    while (collected < options.max_bytes) {
        const std::size_t remaining = options.max_bytes - collected;
        const std::size_t requested =
            scratch.size() < remaining ? scratch.size() : remaining;
        auto step = reader.read_some(scratch.first(requested));
        if (!step)
            return std::unexpected(Error{
                ReadFailure::reader_error, collected,
                std::optional<E>(std::in_place, std::move(step.error())), true,
                std::nullopt});
        if (step->count > requested)
            return std::unexpected(
                Error{ReadFailure::invalid_count, collected, std::nullopt, false,
                      std::nullopt});
        if (step->count > 0) {
            detail::append_read_chunk(out, scratch.first(step->count), options.max_bytes);
            collected += step->count;
        }
        if (step->eof)
            return out;
        if (step->count == 0)
            return std::unexpected(
                Error{ReadFailure::no_progress, collected, std::nullopt, true,
                      std::nullopt});
    }

    // Reached options.max_bytes without observing EOF; probe at most one byte.
    auto probe = reader.read_some(scratch.first(std::size_t{1}));
    if (!probe)
        return std::unexpected(Error{
            ReadFailure::reader_error, collected,
            std::optional<E>(std::in_place, std::move(probe.error())), true,
            std::nullopt});
    if (probe->count > std::size_t{1})
        return std::unexpected(
            Error{ReadFailure::invalid_count, collected, std::nullopt, false,
                  std::nullopt});
    if (probe->count == std::size_t{1}) {
        const bool can_add = collected < std::numeric_limits<std::size_t>::max();
        return std::unexpected(Error{
            ReadFailure::limit_exceeded,
            can_add ? collected + std::size_t{1} : collected,
            std::nullopt, can_add, std::nullopt});
    }
    if (probe->eof)
        return out;
    return std::unexpected(
        Error{ReadFailure::no_progress, collected, std::nullopt, true, std::nullopt});
}

// Bounded synchronous whole-stream read into a validated owning cx::Text.
// Collects bounded bytes via read_bytes and validates strict RFC 3629 UTF-8
// once at EOF using cx::Text::from_utf8. Supports multi-byte sequences split
// across arbitrary chunks, preserves embedded NUL, never replaces bytes, and
// reports the exact byte offset in the complete stream on invalid/truncated
// UTF-8. Standard allocation failures propagate normally.
template <class Reader>
    requires std::same_as<detail::read_result<Reader>,
                          Result<Read, typename detail::read_result<Reader>::error_type>>
[[nodiscard]] auto read_text(Reader &reader, MutableBytes scratch,
                             ReadOptions options = {})
    -> Result<Text, ReadError<typename detail::read_result<Reader>::error_type>> {
    using E = typename detail::read_result<Reader>::error_type;
    using Error = ReadError<E>;

    auto bytes = read_bytes(reader, scratch, options);
    if (!bytes)
        return std::unexpected(std::move(bytes.error()));

    const Buffer &collected = *bytes;
    const std::size_t total = collected.size();
    auto text = Text::from_utf8(collected.bytes());
    if (!text)
        return std::unexpected(Error{ReadFailure::invalid_utf8, total, std::nullopt,
                                     true, text.error().byte_offset()});
    return std::move(*text);
}

} // namespace cx::io
