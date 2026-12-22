// SPDX-License-Identifier: Apache-2.0
#include <cx/core/transfer.hpp>
#include <array>
#include <limits>

namespace {
enum class ReadError { would_block };
enum class WriteError { blocked, full };
enum class Mode { normal, zero, error_second, invalid_first, invalid_second };
constexpr std::array<std::byte, 7> data{
    std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4},
    std::byte{5}, std::byte{6}, std::byte{7}};
struct Reader {
    std::size_t chunk = 3, cursor = 0, calls = 0;
    Mode mode = Mode::normal;
    std::array<std::size_t, 8> requests{};
    constexpr cx::Result<cx::io::Read, ReadError> read_some(cx::MutableBytes out) {
        if (calls < requests.size()) requests[calls] = out.size();
        ++calls;
        if (mode == Mode::zero) return cx::io::Read{0, false};
        if (mode == Mode::error_second && calls == 2)
            return std::unexpected(ReadError::would_block);
        if (mode == Mode::invalid_first)
            return cx::io::Read{std::numeric_limits<std::size_t>::max(), false};
        auto n = data.size() - cursor;
        if (n > out.size()) n = out.size();
        if (n > chunk) n = chunk;
        for (std::size_t i = 0; i < n; ++i) out[i] = data[cursor + i];
        cursor += n;
        return cx::io::Read{n, cursor == data.size()};
    }
};
struct Writer {
    std::size_t chunk = 2, cursor = 0, calls = 0;
    Mode mode = Mode::normal;
    std::array<std::byte, 9> output{};
    constexpr cx::Result<std::size_t, WriteError> write_some(cx::Bytes input) {
        ++calls;
        if (mode == Mode::zero) return 0;
        if (mode == Mode::error_second && calls == 2)
            return std::unexpected(WriteError::blocked);
        if (mode == Mode::invalid_second && calls == 2)
            return std::numeric_limits<std::size_t>::max();
        auto n = input.size();
        if (n > chunk) n = chunk;
        if (n > output.size() - cursor) return std::unexpected(WriteError::full);
        for (std::size_t i = 0; i < n; ++i) output[cursor + i] = input[i];
        cursor += n;
        return n;
    }
};
constexpr bool contracts() {
    using cx::io::CopyFailure;
    using cx::io::TransferCompletion;
    std::array<std::byte, 4> scratch{};
    Reader source;
    Writer sink;
    auto copied = cx::io::transfer(source, sink, scratch);
    if (!copied || copied->completion != TransferCompletion::eof ||
        copied->consumed != 7 || copied->accepted != 7 || source.calls != 3 || sink.calls != 5)
        return false;
    for (std::size_t i = 0; i < data.size(); ++i)
        if (sink.output[i] != data[i]) return false;
    if (sink.output[data.size()] != std::byte{}) return false;
    Reader limited{4};
    Writer limit_sink;
    auto cap = cx::io::transfer(limited, limit_sink, scratch, {.limit = 5});
    if (!cap || cap->completion != TransferCompletion::limit || cap->consumed != 5 ||
        cap->accepted != 5 || limited.cursor != 5 || limited.calls != 2 ||
        limited.requests[0] != 4 || limited.requests[1] != 1) return false;
    Reader exact_source{4};
    Writer exact_sink;
    auto exact = cx::io::transfer(exact_source, exact_sink, scratch, {.exact = 7});
    if (!exact || exact->completion != TransferCompletion::exact ||
        exact->consumed != 7 || exact->accepted != 7 || exact_source.calls != 2 ||
        exact_source.requests[1] != 3) return false; // Final block also carries EOF.
    Reader short_source{4};
    Writer short_sink;
    auto shortfall = cx::io::transfer(short_source, short_sink, scratch, {.exact = 9});
    if (shortfall || shortfall.error().reason != CopyFailure::end_of_stream ||
        shortfall.error().consumed != 7 || shortfall.error().accepted != 7 ||
        shortfall.error().pending != 0 || !shortfall.error().progressKnown) return false;
    Reader blocked_reader{3, 0, 0, Mode::error_second};
    Writer read_sink;
    auto read_error = cx::io::transfer(blocked_reader, read_sink, scratch);
    if (read_error || read_error.error().reason != CopyFailure::reader_error ||
        read_error.error().consumed != 3 || read_error.error().accepted != 3 ||
        !read_error.error().readerCause ||
        *read_error.error().readerCause != ReadError::would_block ||
        read_error.error().writerCause || read_error.error().pending != 0 ||
        blocked_reader.calls != 2) return false;
    Reader write_source{4};
    Writer blocked_writer{1, 0, 0, Mode::error_second};
    auto write_error = cx::io::transfer(write_source, blocked_writer, scratch);
    if (write_error || write_error.error().reason != CopyFailure::writer_error ||
        write_error.error().consumed != 4 || write_error.error().accepted != 1 ||
        write_error.error().pending != 3 || !write_error.error().progressKnown ||
        write_error.error().readerCause || !write_error.error().writerCause ||
        *write_error.error().writerCause != WriteError::blocked || write_source.calls != 1 ||
        blocked_writer.calls != 2 || scratch[1] != data[1]) return false;
    Reader stalled_reader{3, 0, 0, Mode::zero};
    Writer stalled_read_sink;
    auto read_zero = cx::io::transfer(stalled_reader, stalled_read_sink, scratch);
    if (read_zero || read_zero.error().reason != CopyFailure::no_progress ||
        read_zero.error().consumed != 0 || stalled_reader.calls != 1 ||
        stalled_read_sink.calls != 0) return false;
    Reader stalled_write_source;
    Writer stalled_writer{2, 0, 0, Mode::zero};
    auto write_zero = cx::io::transfer(stalled_write_source, stalled_writer, scratch);
    if (write_zero || write_zero.error().reason != CopyFailure::no_progress ||
        write_zero.error().consumed != 3 || write_zero.error().accepted != 0 ||
        write_zero.error().pending != 3 || stalled_write_source.calls != 1 ||
        stalled_writer.calls != 1) return false;
    Reader forged_reader{3, 0, 0, Mode::invalid_first};
    Writer no_writer;
    auto invalid_read = cx::io::transfer(forged_reader, no_writer, scratch);
    if (invalid_read || invalid_read.error().reason != CopyFailure::invalid_read_count ||
        invalid_read.error().consumed != 0 || invalid_read.error().accepted != 0 ||
        invalid_read.error().progressKnown || invalid_read.error().pending != 0 ||
        no_writer.calls != 0) return false;
    Reader forged_write_source{4};
    Writer forged_writer{2, 0, 0, Mode::invalid_second};
    auto invalid_write = cx::io::transfer(forged_write_source, forged_writer, scratch);
    if (invalid_write || invalid_write.error().reason != CopyFailure::invalid_write_count ||
        invalid_write.error().consumed != 4 || invalid_write.error().accepted != 2 ||
        invalid_write.error().progressKnown || invalid_write.error().pending != 2 ||
        forged_write_source.calls != 1 || forged_writer.calls != 2) return false;
    Reader untouched;
    Writer unused;
    auto zero_limit = cx::io::transfer(untouched, unused, cx::MutableBytes{}, {.limit = 0});
    auto zero_exact = cx::io::transfer(untouched, unused, cx::MutableBytes{}, {.exact = 0});
    auto bad_options = cx::io::transfer(untouched, unused, scratch, {.limit = 0, .exact = 0});
    auto no_scratch = cx::io::transfer(untouched, unused, cx::MutableBytes{});
    return zero_limit && zero_limit->completion == TransferCompletion::limit &&
           zero_exact && zero_exact->completion == TransferCompletion::exact &&
           !bad_options && bad_options.error().reason == CopyFailure::invalid_options &&
           !no_scratch && no_scratch.error().reason == CopyFailure::empty_scratch &&
           untouched.calls == 0 && unused.calls == 0;
}
static_assert(contracts());
static_assert(sizeof(cx::Error) == 2);
constexpr auto max_count = std::numeric_limits<std::uint64_t>::max();
static_assert(cx::io::detail::transfer_count_fits(max_count - 1, 1));
static_assert(!cx::io::detail::transfer_count_fits(max_count - 1, 2));
static_assert(!cx::io::detail::transfer_count_fits(max_count, 1));
static_assert(cx::io::detail::transfer_request_size(4, max_count) == 4);
static_assert(cx::io::detail::transfer_request_size(4, 1) == 1);
} // namespace
int main() { return contracts() ? 0 : 1; }
