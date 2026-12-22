// SPDX-License-Identifier: Apache-2.0
#include <cx/core/stream.hpp>
#include <array>
#include <limits>

namespace {
enum class Failure { would_block, broken };
enum class Mode { normal, zero, error_after_prefix, invalid_after_prefix };
constexpr std::array<std::byte, 6> input{
    std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}, std::byte{5}, std::byte{6}};

struct Reader {
    std::size_t length = input.size(), cursor = 0, calls = 0;
    Mode mode = Mode::normal;
    constexpr cx::Result<cx::io::Read, Failure> read_some(cx::MutableBytes out) {
        ++calls;
        if (mode == Mode::zero) return cx::io::Read{0, false};
        if (calls == 2 && mode == Mode::error_after_prefix)
            return std::unexpected(Failure::would_block);
        if (calls == 2 && mode == Mode::invalid_after_prefix)
            return cx::io::Read{std::numeric_limits<std::size_t>::max(), false};
        auto n = length - cursor;
        if (n > out.size()) n = out.size();
        if (n > 2) n = 2;
        for (std::size_t i = 0; i < n; ++i) out[i] = input[cursor + i];
        cursor += n;
        return cx::io::Read{n, cursor == length};
    }
};
struct Writer {
    std::array<std::byte, 8> output{};
    std::size_t cursor = 0, calls = 0;
    Mode mode = Mode::normal;
    constexpr cx::Result<std::size_t, Failure> write_some(cx::Bytes bytes) {
        ++calls;
        if (mode == Mode::zero) return 0;
        if (calls == 2 && mode == Mode::error_after_prefix)
            return std::unexpected(Failure::would_block);
        if (calls == 2 && mode == Mode::invalid_after_prefix)
            return std::numeric_limits<std::size_t>::max();
        auto n = bytes.size();
        if (n > 2) n = 2;
        if (n > output.size() - cursor) return std::unexpected(Failure::broken);
        for (std::size_t i = 0; i < n; ++i) output[cursor + i] = bytes[i];
        cursor += n;
        return n;
    }
};
constexpr bool contracts() {
    using cx::io::TransferFailure;
    std::array<std::byte, 6> output{};
    Reader reader;
    auto exact = cx::io::read_exact(reader, output);
    if (!exact || *exact != input.size() || output != input || reader.calls != 3)
        return false; // The final short block carries EOF and exactly satisfies the request.
    Reader empty_reader;
    auto empty_read = cx::io::read_exact(empty_reader, cx::MutableBytes{});
    if (!empty_read || *empty_read != 0 || empty_reader.calls != 0) return false;
    Reader early{3};
    auto eof = cx::io::read_exact(early, output);
    if (eof || eof.error().reason != TransferFailure::end_of_stream ||
        eof.error().transferred != 3 || !eof.error().progressKnown || eof.error().cause)
        return false;
    Reader stalled{input.size(), 0, 0, Mode::zero};
    auto no_read = cx::io::read_exact(stalled, output);
    if (no_read || no_read.error().reason != TransferFailure::no_progress ||
        no_read.error().transferred != 0 || stalled.calls != 1) return false;
    Reader blocked{input.size(), 0, 0, Mode::error_after_prefix};
    auto read_error = cx::io::read_exact(blocked, output);
    if (read_error || read_error.error().reason != TransferFailure::operation_error ||
        read_error.error().transferred != 2 || !read_error.error().progressKnown ||
        !read_error.error().cause || *read_error.error().cause != Failure::would_block ||
        blocked.calls != 2) return false; // No busy retry of an upstream error.
    Reader forged{input.size(), 0, 0, Mode::invalid_after_prefix};
    auto read_invalid = cx::io::read_exact(forged, output);
    if (read_invalid || read_invalid.error().reason != TransferFailure::invalid_count ||
        read_invalid.error().transferred != 2 || read_invalid.error().progressKnown ||
        read_invalid.error().cause || forged.calls != 2) return false;
    Writer writer;
    auto all = cx::io::write_all(writer, input);
    if (!all || *all != input.size() || writer.calls != 3) return false;
    for (std::size_t i = 0; i < input.size(); ++i)
        if (writer.output[i] != input[i]) return false;
    if (writer.output[input.size()] != std::byte{}) return false;
    Writer empty_writer;
    auto empty_write = cx::io::write_all(empty_writer, cx::Bytes{});
    if (!empty_write || *empty_write != 0 || empty_writer.calls != 0) return false;
    Writer stopped{{}, 0, 0, Mode::zero};
    auto no_write = cx::io::write_all(stopped, input);
    if (no_write || no_write.error().reason != TransferFailure::no_progress ||
        no_write.error().transferred != 0 || stopped.calls != 1) return false;
    Writer unavailable{{}, 0, 0, Mode::error_after_prefix};
    auto write_error = cx::io::write_all(unavailable, input);
    if (write_error || write_error.error().reason != TransferFailure::operation_error ||
        write_error.error().transferred != 2 || !write_error.error().progressKnown ||
        !write_error.error().cause || *write_error.error().cause != Failure::would_block ||
        unavailable.calls != 2 || unavailable.output[2] != std::byte{}) return false;
    Writer bad_count{{}, 0, 0, Mode::invalid_after_prefix};
    auto write_invalid = cx::io::write_all(bad_count, input);
    return !write_invalid && write_invalid.error().reason == TransferFailure::invalid_count &&
           write_invalid.error().transferred == 2 && !write_invalid.error().progressKnown &&
           !write_invalid.error().cause && bad_count.calls == 2;
}
static_assert(contracts());
static_assert(sizeof(cx::Error) == 2);
} // namespace
int main() { return contracts() ? 0 : 1; }
