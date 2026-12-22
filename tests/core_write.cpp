// SPDX-License-Identifier: Apache-2.0
#include <cx/core/write.hpp>

#include <array>
#include <limits>
#include <type_traits>

namespace {
enum class Failure { would_block, full };
enum class Mode { normal, zero, blocked, invalid };

struct Writer {
    std::array<std::byte, 32> output{};
    std::size_t accepted = 0, calls = 0, flushes = 0, closes = 0;
    Mode mode = Mode::normal;

    cx::Result<std::size_t, Failure> write_some(cx::Bytes bytes) {
        ++calls;
        if (mode == Mode::zero) return 0;
        if (calls == 2 && mode == Mode::blocked)
            return std::unexpected(Failure::would_block);
        if (calls == 2 && mode == Mode::invalid)
            return std::numeric_limits<std::size_t>::max();
        const auto count = bytes.size() < 2 ? bytes.size() : std::size_t{2};
        if (count > output.size() - accepted)
            return std::unexpected(Failure::full);
        for (std::size_t i = 0; i < count; ++i)
            output[accepted + i] = bytes[i];
        accepted += count;
        return count;
    }
    void flush() { ++flushes; }
    void close() { ++closes; }
};

bool equals(const Writer &writer, std::string_view expected) {
    if (writer.accepted != expected.size() || writer.flushes || writer.closes)
        return false;
    for (std::size_t i = 0; i < expected.size(); ++i)
        if (writer.output[i] != std::byte(static_cast<unsigned char>(expected[i])))
            return false;
    return writer.output[expected.size()] == std::byte{};
}

bool contracts() {
    // A, embedded NUL, two Chinese scalars and an emoji: 12 bytes, 5 scalars.
    constexpr char raw[] = "A\0\xE5\xB0\x8F\xE6\xBB\xA1\xF0\x9F\x9A\x80";
    const auto checked = cx::TextView::check(raw);
    if (!checked || checked->byte_size() != 12 || checked->code_points() != 5)
        return false;
    Writer view_writer;
    auto result = cx::io::write_text(view_writer, *checked);
    static_assert(std::is_same_v<decltype(result),
                  cx::Result<std::size_t, cx::io::TransferError<Failure>>>);
    if (!result || *result != 12 || view_writer.calls != 6 ||
        !equals(view_writer, std::string_view(raw, 12))) return false;

    const auto owner = cx::Text::from_utf8(raw);
    if (!owner) return false;
    Writer owner_writer;
    auto owned_result = cx::io::write_text(owner_writer, *owner);
    if (!owned_result || !equals(owner_writer, std::string_view(raw, 12))) return false;

    Writer temporary_writer;
    auto temporary_result = cx::io::write_text(temporary_writer,
                                              cx::Text::from_utf8("ASCII").value());
    if (!temporary_result || !equals(temporary_writer, "ASCII")) return false;
    Writer empty_writer;
    auto empty_result = cx::io::write_text(empty_writer, cx::Text{});
    if (!empty_result || *empty_result != 0 || empty_writer.calls != 0) return false;

    Writer zero;
    zero.mode = Mode::zero;
    auto stalled = cx::io::write_text(zero, *checked);
    if (stalled || stalled.error().reason != cx::io::TransferFailure::no_progress ||
        stalled.error().transferred != 0 || !stalled.error().progressKnown ||
        stalled.error().cause || zero.calls != 1) return false;

    Writer blocked;
    blocked.mode = Mode::blocked;
    auto failure = cx::io::write_text(blocked, *checked);
    if (failure || failure.error().reason != cx::io::TransferFailure::operation_error ||
        failure.error().transferred != 2 || !failure.error().progressKnown ||
        !failure.error().cause || *failure.error().cause != Failure::would_block ||
        blocked.calls != 2 || !equals(blocked, std::string_view(raw, 2))) return false;

    Writer invalid;
    invalid.mode = Mode::invalid;
    auto bad = cx::io::write_text(invalid, *checked);
    return !bad && bad.error().reason == cx::io::TransferFailure::invalid_count &&
           bad.error().transferred == 2 && !bad.error().progressKnown &&
           !bad.error().cause && invalid.calls == 2 &&
           equals(invalid, std::string_view(raw, 2));
}
static_assert(sizeof(cx::Error) == 2);
} // namespace

int main() { return contracts() ? 0 : 1; }
