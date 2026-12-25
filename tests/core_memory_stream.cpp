// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <limits>
#include <type_traits>

#include <cx/core/memory_stream.hpp>

namespace {

[[noreturn]] void fail(const char *msg, int line) {
    std::cerr << "FAIL line " << line << ": " << msg << '\n';
    std::exit(1);
}

#define CHECK(expr)                                                                                \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(expr))                                                                               \
            fail(#expr, __LINE__);                                                                 \
    } while (false)

// ============================================================================
// Static Constructor, Protocol, and noexcept Contracts
// ============================================================================

static_assert(!std::is_default_constructible_v<cx::io::SpanReader>);
static_assert(!std::is_default_constructible_v<cx::io::SpanWriter>);
static_assert(std::is_constructible_v<cx::io::SpanReader, cx::Bytes>);
static_assert(!std::is_convertible_v<cx::Bytes, cx::io::SpanReader>);
static_assert(std::is_constructible_v<cx::io::SpanWriter, cx::MutableBytes>);
static_assert(!std::is_convertible_v<cx::MutableBytes, cx::io::SpanWriter>);

static_assert(std::same_as<decltype(std::declval<cx::io::SpanReader &>().read_some(
                               std::declval<cx::MutableBytes>())),
                           cx::Result<cx::io::Read, cx::io::MemoryStreamError>>);
static_assert(std::same_as<decltype(std::declval<cx::io::SpanWriter &>().write_some(
                               std::declval<cx::Bytes>())),
                           cx::Result<std::size_t, cx::io::MemoryStreamError>>);

static_assert(noexcept(std::declval<const cx::io::SpanReader &>().position()));
static_assert(noexcept(std::declval<const cx::io::SpanReader &>().remaining()));
static_assert(noexcept(std::declval<cx::io::SpanReader &>().read_some(
    std::declval<cx::MutableBytes>())));
static_assert(noexcept(std::declval<const cx::io::SpanWriter &>().position()));
static_assert(noexcept(std::declval<const cx::io::SpanWriter &>().remaining()));
static_assert(
    noexcept(std::declval<cx::io::SpanWriter &>().write_some(std::declval<cx::Bytes>())));
static_assert(cx::io::error_code(cx::io::MemoryStreamError::no_space) == "cx.io.no_space");

constexpr std::byte B(unsigned v) noexcept { return static_cast<std::byte>(v); }

void test_span_reader_chunks_eof_and_zero(std::uint64_t &checks) {
    const std::array<std::byte, 10> src{
        B(0x00), B(0x11), B(0x22), B(0x33), B(0x00),
        B(0x55), B(0x66), B(0x77), B(0x88), B(0x99),
    };
    cx::io::SpanReader reader(cx::Bytes{src});
    CHECK(reader.position() == 0);
    CHECK(reader.remaining() == 10);

    // Zero-length read at start: must NOT infer EOF or advance cursor.
    auto z0 = reader.read_some(cx::MutableBytes{});
    if (!z0) {
        fail("zero read at start failed", __LINE__);
        return;
    }
    CHECK(z0->count == 0 && !z0->eof);
    CHECK(reader.position() == 0 && reader.remaining() == 10);

    // Short read 1: 3 bytes (not EOF).
    std::array<std::byte, 4> chunk{B(0xAA), B(0xAA), B(0xAA), B(0xAA)};
    auto r1 = reader.read_some(cx::MutableBytes{chunk}.subspan(0, 3));
    if (!r1) {
        fail("r1 failed", __LINE__);
        return;
    }
    CHECK(r1->count == 3 && !r1->eof);
    CHECK(reader.position() == 3 && reader.remaining() == 7);
    CHECK(chunk[0] == B(0x00) && chunk[1] == B(0x11) && chunk[2] == B(0x22) &&
          chunk[3] == B(0xAA));

    // Short read 2: 4 bytes (not EOF).
    auto r2 = reader.read_some(cx::MutableBytes{chunk});
    if (!r2) {
        fail("r2 failed", __LINE__);
        return;
    }
    CHECK(r2->count == 4 && !r2->eof);
    CHECK(reader.position() == 7 && reader.remaining() == 3);
    CHECK(chunk[0] == B(0x33) && chunk[1] == B(0x00) && chunk[2] == B(0x55) &&
          chunk[3] == B(0x66));

    // Zero-length read mid-stream.
    auto z1 = reader.read_some(cx::MutableBytes{});
    if (!z1) {
        fail("zero read mid-stream failed", __LINE__);
        return;
    }
    CHECK(z1->count == 0 && !z1->eof && reader.position() == 7);

    // Oversized final read: asks for 4 bytes when 3 remain -> copies 3, sets eof=true, preserves tail.
    std::array<std::byte, 4> tail{B(0xEE), B(0xEE), B(0xEE), B(0xEE)};
    auto r3 = reader.read_some(cx::MutableBytes{tail});
    if (!r3) {
        fail("r3 failed", __LINE__);
        return;
    }
    CHECK(r3->count == 3 && r3->eof);
    CHECK(reader.position() == 10 && reader.remaining() == 0);
    CHECK(tail[0] == B(0x77) && tail[1] == B(0x88) && tail[2] == B(0x99) && tail[3] == B(0xEE));

    // Zero-length read at EOF must still NOT infer EOF.
    auto z2 = reader.read_some(cx::MutableBytes{});
    if (!z2) {
        fail("zero read at EOF failed", __LINE__);
        return;
    }
    CHECK(z2->count == 0 && !z2->eof && reader.position() == 10);

    // Nonzero read at EOF returns Read{0, true}.
    auto r4 = reader.read_some(cx::MutableBytes{tail});
    if (!r4) {
        fail("r4 failed", __LINE__);
        return;
    }
    CHECK(r4->count == 0 && r4->eof && reader.position() == 10);

    // Empty source: zero-length read -> {0, false}, nonzero read -> {0, true}.
    cx::io::SpanReader empty_reader(cx::Bytes{});
    CHECK(empty_reader.position() == 0 && empty_reader.remaining() == 0);
    auto ez = empty_reader.read_some(cx::MutableBytes{});
    auto en = empty_reader.read_some(cx::MutableBytes{tail}.subspan(0, 1));
    if (!ez || !en) {
        fail("empty_reader failed", __LINE__);
        return;
    }
    CHECK(ez->count == 0 && !ez->eof);
    CHECK(en->count == 0 && en->eof);
}

void test_span_writer_capacity_zero_and_errors(std::uint64_t &checks) {
    std::array<std::byte, 7> dst{B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC)};
    {
        cx::io::SpanWriter writer(cx::MutableBytes{dst});
        CHECK(writer.position() == 0 && writer.remaining() == 7);

        // Zero write at start succeeds with 0.
        auto zw0 = writer.write_some(cx::Bytes{});
        if (!zw0) {
            fail("zero write at start failed", __LINE__);
            return;
        }
        CHECK(*zw0 == 0 && writer.position() == 0 && writer.remaining() == 7);

        // First chunk: 3 bytes (including embedded NUL).
        const std::array<std::byte, 3> p1{B(0x00), B(0x41), B(0x42)};
        auto w1 = writer.write_some(cx::Bytes{p1});
        if (!w1) {
            fail("w1 failed", __LINE__);
            return;
        }
        CHECK(*w1 == 3 && writer.position() == 3 && writer.remaining() == 4);

        // Partial capacity write: 6 bytes offered when 4 remain -> accepts 4.
        const std::array<std::byte, 6> p2{B(0x10), B(0x20), B(0x30), B(0x40), B(0x50), B(0x60)};
        auto w2 = writer.write_some(cx::Bytes{p2});
        if (!w2) {
            fail("w2 partial write failed", __LINE__);
            return;
        }
        CHECK(*w2 == 4 && writer.position() == 7 && writer.remaining() == 0);

        // Zero write at full capacity still succeeds with 0.
        auto zw_full = writer.write_some(cx::Bytes{});
        if (!zw_full) {
            fail("zero write at full capacity failed", __LINE__);
            return;
        }
        CHECK(*zw_full == 0 && writer.position() == 7);

        // Nonzero write at full capacity fails with no_space and zero new progress.
        auto w_fail = writer.write_some(cx::Bytes{p2}.subspan(4, 2));
        if (w_fail) {
            fail("expected no_space on full writer", __LINE__);
            return;
        }
        CHECK(w_fail.error() == cx::io::MemoryStreamError::no_space);
        CHECK(writer.position() == 7 && writer.remaining() == 0);
    }
    CHECK(dst[0] == B(0x00) && dst[1] == B(0x41) && dst[2] == B(0x42) && dst[3] == B(0x10) &&
          dst[4] == B(0x20) && dst[5] == B(0x30) && dst[6] == B(0x40));

    // Zero-capacity writer: zero write succeeds, nonzero write fails with no_space.
    cx::io::SpanWriter empty_writer(cx::MutableBytes{});
    auto ew0 = empty_writer.write_some(cx::Bytes{});
    const std::array<std::byte, 1> one{B(0x01)};
    auto ew1 = empty_writer.write_some(cx::Bytes{one});
    if (!ew0 || ew1) {
        fail("empty_writer contract mismatch", __LINE__);
        return;
    }
    CHECK(*ew0 == 0 && ew1.error() == cx::io::MemoryStreamError::no_space);
}

void test_read_exact_and_write_all_integration(std::uint64_t &checks) {
    // 1. Exact full read_exact (final chunk carries eof=true and succeeds).
    const std::array<std::byte, 6> src{B(0x01), B(0x00), B(0x02), B(0x03), B(0x04), B(0x05)};
    {
        cx::io::SpanReader reader(cx::Bytes{src});
        std::array<std::byte, 6> out{};
        auto r = cx::io::read_exact(reader, cx::MutableBytes{out});
        if (!r) {
            fail("exact full read_exact failed", __LINE__);
            return;
        }
        CHECK(*r == 6 && reader.position() == 6 && reader.remaining() == 0);
        CHECK(out == src);

        // Empty read_exact after EOF succeeds with 0 without probing.
        auto rz = cx::io::read_exact(reader, cx::MutableBytes{});
        if (!rz) {
            fail("empty read_exact failed", __LINE__);
            return;
        }
        CHECK(*rz == 0);
    }

    // 2. Short read_exact -> end_of_stream with confirmed prefix transferred.
    {
        cx::io::SpanReader reader(cx::Bytes{src});
        std::array<std::byte, 2> head{};
        auto r_head = cx::io::read_exact(reader, cx::MutableBytes{head});
        if (!r_head) {
            fail("read_exact head failed", __LINE__);
            return;
        }
        CHECK(*r_head == 2 && head[0] == B(0x01) && head[1] == B(0x00));

        std::array<std::byte, 6> rest{B(0xFF), B(0xFF), B(0xFF), B(0xFF), B(0xFF), B(0xFF)};
        auto r_short = cx::io::read_exact(reader, cx::MutableBytes{rest});
        if (r_short) {
            fail("expected end_of_stream from read_exact", __LINE__);
            return;
        }
        CHECK(r_short.error().reason == cx::io::TransferFailure::end_of_stream);
        CHECK(r_short.error().transferred == 4);
        CHECK(!r_short.error().cause.has_value());
        CHECK(r_short.error().progressKnown);
        CHECK(reader.position() == 6 && reader.remaining() == 0);
        CHECK(rest[0] == B(0x02) && rest[1] == B(0x03) && rest[2] == B(0x04) &&
              rest[3] == B(0x05) && rest[4] == B(0xFF) && rest[5] == B(0xFF));
    }

    // 3. Exact write_all and over-capacity write_all -> operation_error + confirmed prefix.
    std::array<std::byte, 6> dst{B(0xEE), B(0xEE), B(0xEE), B(0xEE), B(0xEE), B(0xEE)};
    {
        cx::io::SpanWriter writer(cx::MutableBytes{dst});
        auto w_head = cx::io::write_all(writer, cx::Bytes{src}.subspan(0, 2));
        if (!w_head) {
            fail("write_all head failed", __LINE__);
            return;
        }
        CHECK(*w_head == 2 && writer.position() == 2 && writer.remaining() == 4);

        // Offer 6 bytes with 4 remaining: step 1 writes 4, step 2 returns no_space.
        auto w_over = cx::io::write_all(writer, cx::Bytes{src});
        if (w_over) {
            fail("expected operation_error from over-capacity write_all", __LINE__);
            return;
        }
        CHECK(w_over.error().reason == cx::io::TransferFailure::operation_error);
        CHECK(w_over.error().transferred == 4);
        CHECK(w_over.error().cause.has_value() &&
              *w_over.error().cause == cx::io::MemoryStreamError::no_space);
        CHECK(w_over.error().progressKnown);
        CHECK(writer.position() == 6 && writer.remaining() == 0);

        // Empty write_all at full capacity still succeeds with 0.
        auto wz = cx::io::write_all(writer, cx::Bytes{});
        if (!wz) {
            fail("empty write_all at full capacity failed", __LINE__);
            return;
        }
        CHECK(*wz == 0);
    }
    CHECK(dst[0] == B(0x01) && dst[1] == B(0x00) && dst[2] == B(0x01) && dst[3] == B(0x00) &&
          dst[4] == B(0x02) && dst[5] == B(0x03));
}


void test_span_seek(std::uint64_t &checks) {
    using cx::io::MemoryStreamError;
    const std::array<std::byte, 3> src{B(0), B(2), B(3)};
    cx::io::SpanReader reader(cx::Bytes{src});
    std::array<std::byte, 1> out{};
    CHECK(reader.seek(2));
    CHECK(reader.position() == 2 && reader.remaining() == 1);
    auto last = reader.read_some(out);
    CHECK(last && last->eof && out[0] == B(3));
    CHECK(reader.seek(0));
    auto first = reader.read_some(out);
    CHECK(first && !first->eof && out[0] == B(0));
    auto bad = reader.seek((std::numeric_limits<std::size_t>::max)());
    CHECK(!bad && bad.error() == MemoryStreamError::out_of_range);
    CHECK(reader.position() == 1 && reader.remaining() == 2);
    CHECK(reader.seek(src.size()));
    auto eof = reader.read_some(out);
    CHECK(eof && eof->count == 0 && eof->eof);
    cx::io::SpanReader empty(cx::Bytes{});
    CHECK(empty.seek(0));
    CHECK(!empty.seek(1));

    std::array<std::byte, 3> dst{B(9), B(8), B(7)};
    {
        cx::io::SpanWriter writer(cx::MutableBytes{dst});
        CHECK(writer.seek(2));
        CHECK(writer.position() == 2 && writer.remaining() == 1);
        CHECK(writer.write_some(cx::Bytes{src}.first(1)).value() == 1);
        CHECK(writer.seek(0));
        CHECK(writer.write_some(cx::Bytes{src}.subspan(1, 1)).value() == 1);
        auto invalid = writer.seek(4);
        CHECK(!invalid && invalid.error() == MemoryStreamError::out_of_range);
        CHECK(writer.position() == 1 && writer.remaining() == 2);
        CHECK(writer.seek(dst.size()));
        CHECK(!writer.write_some(src));
    }
    CHECK((dst == std::array<std::byte, 3>{B(2), B(8), B(0)}));
    cx::io::SpanWriter empty_writer(cx::MutableBytes{});
    CHECK(empty_writer.seek(0));
    CHECK(!empty_writer.seek(1));
    CHECK(cx::io::error_code(MemoryStreamError::out_of_range) == "cx.io.out_of_range");
}

#ifndef CX_MEMORY_STREAM_STRICT_TEST
void test_overlap_safe_copies(std::uint64_t &checks) {
    // 1. SpanReader overlap: dst > src (shift right by 2 within same buffer).
    {
        std::array<std::byte, 8> buf{B(1), B(2), B(3), B(4), B(5), B(6), B(7), B(8)};
        cx::io::SpanReader reader(cx::Bytes{buf}.subspan(0, 6));
        auto r = reader.read_some(cx::MutableBytes{buf}.subspan(2, 6));
        if (!r) {
            fail("reader overlap shift-right failed", __LINE__);
            return;
        }
        CHECK(r->count == 6 && r->eof);
        CHECK(buf[0] == B(1) && buf[1] == B(2) && buf[2] == B(1) && buf[3] == B(2) &&
              buf[4] == B(3) && buf[5] == B(4) && buf[6] == B(5) && buf[7] == B(6));
    }

    // 2. SpanReader overlap: dst < src (shift left by 2 within same buffer).
    {
        std::array<std::byte, 8> buf{B(1), B(2), B(3), B(4), B(5), B(6), B(7), B(8)};
        cx::io::SpanReader reader(cx::Bytes{buf}.subspan(2, 6));
        auto r = reader.read_some(cx::MutableBytes{buf}.subspan(0, 6));
        if (!r) {
            fail("reader overlap shift-left failed", __LINE__);
            return;
        }
        CHECK(r->count == 6 && r->eof);
        CHECK(buf[0] == B(3) && buf[1] == B(4) && buf[2] == B(5) && buf[3] == B(6) &&
              buf[4] == B(7) && buf[5] == B(8) && buf[6] == B(7) && buf[7] == B(8));
    }

    // 3. SpanReader overlap: dst == src (in-place identical span).
    {
        std::array<std::byte, 4> buf{B(9), B(8), B(7), B(6)};
        cx::io::SpanReader reader(cx::Bytes{buf});
        auto r = reader.read_some(cx::MutableBytes{buf});
        if (!r) {
            fail("reader overlap in-place failed", __LINE__);
            return;
        }
        CHECK(r->count == 4 && r->eof);
        CHECK(buf[0] == B(9) && buf[1] == B(8) && buf[2] == B(7) && buf[3] == B(6));
    }

    // 4. SpanWriter overlap: dst > src (shift right by 2) and dst < src (shift left by 2).
    {
        std::array<std::byte, 8> buf{B(10), B(20), B(30), B(40), B(50), B(60), B(70), B(80)};
        cx::io::SpanWriter writer(cx::MutableBytes{buf}.subspan(2, 6));
        auto w = writer.write_some(cx::Bytes{buf}.subspan(0, 6));
        if (!w) {
            fail("writer overlap shift-right failed", __LINE__);
            return;
        }
        CHECK(*w == 6);
        CHECK(buf[2] == B(10) && buf[3] == B(20) && buf[4] == B(30) && buf[5] == B(40) &&
              buf[6] == B(50) && buf[7] == B(60));
    }
    {
        std::array<std::byte, 8> buf{B(10), B(20), B(30), B(40), B(50), B(60), B(70), B(80)};
        cx::io::SpanWriter writer(cx::MutableBytes{buf}.subspan(0, 6));
        auto w = writer.write_some(cx::Bytes{buf}.subspan(2, 6));
        if (!w) {
            fail("writer overlap shift-left failed", __LINE__);
            return;
        }
        CHECK(*w == 6);
        CHECK(buf[0] == B(30) && buf[1] == B(40) && buf[2] == B(50) && buf[3] == B(60) &&
              buf[4] == B(70) && buf[5] == B(80));
    }
}
#endif

} // namespace

int main() {
    std::uint64_t checks = 0;
    test_span_reader_chunks_eof_and_zero(checks);
    test_span_writer_capacity_zero_and_errors(checks);
    test_read_exact_and_write_all_integration(checks);
    test_span_seek(checks);
#ifndef CX_MEMORY_STREAM_STRICT_TEST
    test_overlap_safe_copies(checks);
#endif
    std::cout << "PASS core_memory_stream checks=" << checks << '\n';
    return 0;
}
