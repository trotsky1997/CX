// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/core/record_stream.hpp"
#include "../support/cx/core/memory_stream.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <stop_token>
#include <string_view>

namespace {
using namespace cx;
using namespace cx::io;

Bytes as_bytes(std::string_view s) {
    return std::as_bytes(std::span(s.data(), s.size()));
}

bool equals(Bytes bytes, std::string_view s) {
    const auto expected = as_bytes(s);
    return bytes.size() == expected.size() &&
           std::equal(bytes.begin(), bytes.end(), expected.begin());
}

struct ShortReader {
    SpanReader source;
    std::size_t chunk;
    std::size_t calls = 0;
    Result<Read, MemoryStreamError> read_some(MutableBytes destination) {
        ++calls;
        return source.read_some(destination.first(std::min(chunk, destination.size())));
    }
};

struct FaultReader {
    enum class Mode { error, invalid_count, no_progress } mode;
    Result<Read, MemoryStreamError> read_some(MutableBytes destination) {
        switch (mode) {
        case Mode::error: return std::unexpected(MemoryStreamError::no_space);
        case Mode::invalid_count: return Read{destination.size() + 1, false};
        case Mode::no_progress: return Read{0, false};
        }
        return Read{0, false};
    }
};

struct StoppingReader {
    std::stop_source *stop;
    Result<Read, MemoryStreamError> read_some(MutableBytes destination) {
        destination[0] = std::byte{'x'};
        stop->request_stop();
        return Read{1, true};
    }
};

void test_records() {
    for (std::size_t chunk = 1; chunk <= 8; ++chunk) {
        ShortReader source{SpanReader(as_bytes("||abc||||tail|")), chunk};
        std::array<std::byte, 8> scratch{};
        std::array<std::byte, 16> storage{};
        RecordStream stream(source, as_bytes("||"), scratch, storage);
        for (std::string_view expected : {"", "abc", "", "tail|"}) {
            auto next = stream.next();
            assert(next && *next);
            assert(equals((**next).bytes, expected));
            assert((**next).terminated == (expected != "tail|"));
        }
        auto end = stream.next();
        assert(end && !*end);
        const auto calls = source.calls;
        end = stream.next();
        assert(end && !*end && source.calls == calls);
    }
}

void test_overlap_and_binary() {
    ShortReader source{SpanReader(as_bytes("abaababXabab")), 1};
    std::array<std::byte, 3> scratch{};
    std::array<std::byte, 16> storage{};
    RecordStream stream(source, as_bytes("abab"), scratch, storage);
    auto first = stream.next();
    assert(first && *first && equals((**first).bytes, "aba"));
    auto second = stream.next();
    assert(second && *second && equals((**second).bytes, "X"));
    auto end = stream.next();
    assert(end && !*end);

    const char raw[] = {'a', '\0', 'b', '\0', 'c'};
    SpanReader binary(as_bytes(std::string_view(raw, sizeof raw)));
    const char zero[] = {'\0'};
    RecordStream binary_stream(binary, as_bytes(std::string_view(zero, 1)), scratch, storage);
    for (std::string_view expected : {"a", "b", "c"}) {
        auto next = binary_stream.next();
        assert(next && *next && equals((**next).bytes, expected));
    }
}

void test_limits() {
    std::array<std::byte, 2> scratch{};
    std::array<std::byte, 4> storage{};
    SpanReader exact(as_bytes("abcd||"));
    RecordStream a(exact, as_bytes("||"), scratch, storage, {4});
    auto record = a.next();
    assert(record && *record && equals((**record).bytes, "abcd"));
    auto end = a.next();
    assert(end && !*end);

    SpanReader oversized(as_bytes("abcd|"));
    RecordStream b(oversized, as_bytes("||"), scratch, storage, {4});
    auto error = b.next();
    assert(!error && error.error().reason == RecordStreamFailure::record_too_large);
    error = b.next();
    assert(!error && error.error().reason == RecordStreamFailure::terminated);

    SpanReader empty_records(as_bytes("||x"));
    RecordStream c(empty_records, as_bytes("||"), scratch, MutableBytes{}, {0});
    record = c.next();
    assert(record && *record && (**record).bytes.empty());
    record = c.next();
    assert(!record && record.error().reason == RecordStreamFailure::record_too_large);

    SpanReader mismatch(as_bytes("|||x"));
    RecordStream d(mismatch, as_bytes("||y"), scratch, storage, {3});
    error = d.next();
    assert(!error && error.error().reason == RecordStreamFailure::record_too_large);
}

void test_failures_and_cancellation() {
    std::array<std::byte, 4> scratch{};
    std::array<std::byte, 8> storage{};
    for (auto mode : {FaultReader::Mode::error, FaultReader::Mode::invalid_count,
                      FaultReader::Mode::no_progress}) {
        FaultReader source{mode};
        RecordStream stream(source, as_bytes("\n"), scratch, storage);
        auto result = stream.next();
        assert(!result);
        if (mode == FaultReader::Mode::error) {
            assert(result.error().reason == RecordStreamFailure::reader_error);
            assert(result.error().cause == MemoryStreamError::no_space);
        } else if (mode == FaultReader::Mode::invalid_count) {
            assert(result.error().reason == RecordStreamFailure::invalid_count);
            assert(!result.error().progress_known);
        } else {
            assert(result.error().reason == RecordStreamFailure::no_progress);
        }
    }
    ShortReader source{SpanReader(as_bytes("abc")), 1};
    RecordStream no_delimiter(source, Bytes{}, scratch, storage);
    auto result = no_delimiter.next();
    assert(!result && result.error().reason == RecordStreamFailure::empty_delimiter);
    RecordStream no_scratch(source, as_bytes("\n"), MutableBytes{}, storage);
    result = no_scratch.next();
    assert(!result && result.error().reason == RecordStreamFailure::empty_buffer);
    std::stop_source stop;
    stop.request_stop();
    RecordStream cancelled(source, as_bytes("\n"), scratch, storage, {}, stop.get_token());
    result = cancelled.next();
    assert(!result && result.error().reason == RecordStreamFailure::cancelled);
    assert(source.calls == 0);
    std::stop_source during_read;
    StoppingReader stopping{&during_read};
    RecordStream interrupted(stopping, as_bytes("\n"), scratch, storage, {},
                             during_read.get_token());
    result = interrupted.next();
    assert(!result && result.error().reason == RecordStreamFailure::cancelled);
}
} // namespace

int main() {
    test_records();
    test_overlap_and_binary();
    test_limits();
    test_failures_and_cancellation();
}
