// SPDX-License-Identifier: Apache-2.0

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <utility>

#include <span>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

namespace {

void check(bool condition, const char *expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "Line %d: %s\n", line, expression);
        std::abort();
    }
}
#define CHECK(...) check(static_cast<bool>((__VA_ARGS__)), #__VA_ARGS__, __LINE__)

void check_error(const cx::BinaryError &error, cx::BinaryErrorKind kind, std::size_t offset) {
    CHECK(error.kind() == kind);
    CHECK(error.byte_offset() == offset);
}

void test_integers() {
    cx::ByteWriter writer(29);
    CHECK(writer.write_u8(0x42));
    CHECK(writer.write_u16_le(0x1234));
    CHECK(writer.write_u16_be(0x5678));
    CHECK(writer.write_u32_le(0x12345678));
    CHECK(writer.write_u32_be(0x89abcdef));
    CHECK(writer.write_u64_le(UINT64_C(0x0123456789abcdef)));
    CHECK(writer.write_u64_be(UINT64_C(0xfedcba9876543210)));
    const std::array<std::byte, 29> expected{
        std::byte{0x42}, std::byte{0x34}, std::byte{0x12}, std::byte{0x56}, std::byte{0x78},
        std::byte{0x78}, std::byte{0x56}, std::byte{0x34}, std::byte{0x12},
        std::byte{0x89}, std::byte{0xab}, std::byte{0xcd}, std::byte{0xef},
        std::byte{0xef}, std::byte{0xcd}, std::byte{0xab}, std::byte{0x89},
        std::byte{0x67}, std::byte{0x45}, std::byte{0x23}, std::byte{0x01},
        std::byte{0xfe}, std::byte{0xdc}, std::byte{0xba}, std::byte{0x98},
        std::byte{0x76}, std::byte{0x54}, std::byte{0x32}, std::byte{0x10}};
    CHECK(writer.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) CHECK(writer.bytes()[i] == expected[i]);
    CHECK(writer.remaining() == 0);
    auto failed = writer.write_u8(1);
    CHECK(!failed);
    check_error(failed.error(), cx::BinaryErrorKind::insufficient_bytes, 29);
    CHECK(writer.position() == 29);

    cx::ByteCursor cursor(writer.bytes());
    CHECK(cursor.read_u8().value() == 0x42);
    CHECK(cursor.read_u16_le().value() == 0x1234);
    CHECK(cursor.read_u16_be().value() == 0x5678);
    CHECK(cursor.read_u32_le().value() == 0x12345678);
    CHECK(cursor.read_u32_be().value() == 0x89abcdef);
    CHECK(cursor.read_u64_le().value() == UINT64_C(0x0123456789abcdef));
    CHECK(cursor.read_u64_be().value() == UINT64_C(0xfedcba9876543210));
    CHECK(cursor.empty());
    CHECK(cursor.consumed().size() == 29);
    CHECK(cursor.remainder().empty());
    auto end = cursor.read_u16_le();
    CHECK(!end);
    check_error(end.error(), cx::BinaryErrorKind::insufficient_bytes, 29);
    CHECK(cursor.position() == 29);
}

void test_varints() {
    constexpr std::array<std::uint64_t, 8> values{
        0, 1, 127, 128, 255, 16384, UINT64_C(0x123456789abcdef0),
        (std::numeric_limits<std::uint64_t>::max)()};
    cx::ByteWriter writer(80);
    for (auto value : values) CHECK(writer.write_varuint(value));
    CHECK(writer.bytes()[0] == std::byte{0});
    CHECK(writer.bytes()[2] == std::byte{0x7f});
    CHECK(writer.bytes()[3] == std::byte{0x80});
    CHECK(writer.bytes()[4] == std::byte{0x01});
    cx::ByteCursor cursor(writer.bytes());
    for (auto value : values) CHECK(cursor.read_varuint().value() == value);
    CHECK(cursor.empty());

    const std::array<std::byte, 3> truncated{std::byte{0x11}, std::byte{0x80}, std::byte{0x80}};
    cx::ByteCursor short_cursor(truncated);
    CHECK(short_cursor.read_u8().value() == 0x11);
    auto short_read = short_cursor.read_varuint();
    CHECK(!short_read);
    check_error(short_read.error(), cx::BinaryErrorKind::insufficient_bytes, 1);
    CHECK(short_cursor.position() == 1);

    const std::array<std::byte, 2> overlong{std::byte{0x80}, std::byte{0x00}};
    cx::ByteCursor invalid(overlong);
    auto invalid_read = invalid.read_varuint();
    CHECK(!invalid_read);
    check_error(invalid_read.error(), cx::BinaryErrorKind::invalid_varint, 0);
    CHECK(invalid.position() == 0);

    std::array<std::byte, 10> overflow{};
    overflow.fill(std::byte{0x80});
    cx::ByteCursor continued(overflow);
    auto continued_read = continued.read_varuint();
    CHECK(!continued_read);
    check_error(continued_read.error(), cx::BinaryErrorKind::invalid_varint, 0);
    overflow[9] = std::byte{0x02};
    cx::ByteCursor too_large(overflow);
    auto overflow_read = too_large.read_varuint();
    CHECK(!overflow_read);
    check_error(overflow_read.error(), cx::BinaryErrorKind::overflow, 0);
    CHECK(too_large.position() == 0);
}

void test_subviews() {
    const std::array<std::byte, 8> input{
        std::byte{0x42}, std::byte{0x05}, std::byte{0x02}, std::byte{0x80},
        std::byte{0x00}, std::byte{0xaa}, std::byte{0xbb}, std::byte{0xcc}};
    cx::ByteCursor root(input);
    CHECK(root.read_u8().value() == 0x42);
    auto child_result = root.read_length_prefixed_cursor();
    CHECK(child_result);
    auto child = *child_result;
    CHECK(root.position() == 7);
    CHECK(child.position() == 0);
    CHECK(child.offset() == 2);
    auto nested_result = child.read_length_prefixed_cursor();
    CHECK(nested_result);
    auto nested = *nested_result;
    CHECK(nested.offset() == 3);
    CHECK(nested.remainder().data() == input.data() + 3);
    auto invalid = nested.read_varuint();
    CHECK(!invalid);
    check_error(invalid.error(), cx::BinaryErrorKind::invalid_varint, 3);
    CHECK(nested.position() == 0);
    CHECK(nested.read_u16_be().value() == 0x8000);
    auto missing = nested.read_u8();
    CHECK(!missing);
    check_error(missing.error(), cx::BinaryErrorKind::insufficient_bytes, 5);
    CHECK(child.read_u16_be().value() == 0xaabb);
    CHECK(root.read_u8().value() == 0xcc);
    CHECK(root.empty());

    const std::array<std::byte, 2> short_input{std::byte{3}, std::byte{0x11}};
    cx::ByteCursor short_cursor(short_input);
    auto short_view = short_cursor.read_length_prefixed();
    CHECK(!short_view);
    check_error(short_view.error(), cx::BinaryErrorKind::insufficient_bytes, 1);
    CHECK(short_cursor.position() == 0);
    auto oversized = short_cursor.read_bytes((std::numeric_limits<std::size_t>::max)());
    CHECK(!oversized);
    CHECK(short_cursor.position() == 0);
    auto empty = short_cursor.read_subcursor(0);
    CHECK(empty && empty->empty());
    CHECK(short_cursor.position() == 0);
}

void test_payload_bound() {
    const std::array<std::byte, 5> input{std::byte{0xff}, std::byte{2},
        std::byte{0}, std::byte{0xa5}, std::byte{0}};
    cx::ByteCursor root(input);
    CHECK(root.read_u8().value() == 0xff);
    auto sub = root.read_subcursor(4);
    CHECK(sub);
    auto too_large = sub->read_length_prefixed(1);
    CHECK(!too_large);
    check_error(too_large.error(), cx::BinaryErrorKind::payload_limit, 1);
    CHECK(too_large.error().code() == "cx.core.binary.payload_limit");
    CHECK(sub->position() == 0 && sub->offset() == 1);
    auto bounded_cursor = sub->read_length_prefixed_cursor(2);
    CHECK(bounded_cursor && bounded_cursor->offset() == 2);
    CHECK(bounded_cursor->read_u8().value() == 0);
    CHECK(bounded_cursor->read_u8().value() == 0xa5);
    CHECK(sub->offset() == 4);
    auto empty = sub->read_length_prefixed(0);
    CHECK(empty && empty->empty() && sub->empty());

    const std::array<std::byte, 1> truncated{std::byte{3}};
    cx::ByteCursor cursor(truncated);
    auto bound_first = cursor.read_length_prefixed_cursor(2);
    CHECK(!bound_first);
    check_error(bound_first.error(), cx::BinaryErrorKind::payload_limit, 0);
    auto short_input = cursor.read_length_prefixed(3);
    CHECK(!short_input);
    check_error(short_input.error(), cx::BinaryErrorKind::insufficient_bytes, 1);
    CHECK(cursor.position() == 0);
}

void test_writer() {
    cx::ByteWriter writer(6);
    CHECK(writer.write_u16_be(0x1234));
    auto failure = writer.write_length_prefixed(writer.bytes());
    CHECK(failure);
    CHECK(writer.size() == 5);
    CHECK(writer.bytes()[2] == std::byte{2});
    CHECK(writer.bytes()[3] == std::byte{0x12});
    CHECK(writer.bytes()[4] == std::byte{0x34});
    auto rejected = writer.write_u16_le(1);
    CHECK(!rejected);
    check_error(rejected.error(), cx::BinaryErrorKind::insufficient_bytes, 5);
    auto rejected_prefix = writer.write_length_prefixed(writer.bytes());
    CHECK(!rejected_prefix);
    check_error(rejected_prefix.error(), cx::BinaryErrorKind::insufficient_bytes, 5);
    CHECK(writer.size() == 5);
    CHECK(writer.write_bytes(writer.bytes().first(1)));
    CHECK(writer.bytes()[5] == std::byte{0x12});
    auto owned = writer.release();
    CHECK(owned.size() == 6);
    CHECK(writer.size() == 0);
    CHECK(writer.remaining() == 6);
    CHECK(writer.write_length_prefixed(cx::Bytes{}));
    CHECK(writer.size() == 1);
    cx::ByteCursor empty(writer.bytes());
    auto payload = empty.read_length_prefixed();
    CHECK(payload && payload->empty());
    CHECK(empty.empty());
    writer.clear();
    CHECK(writer.size() == 0);

    cx::ByteWriter zero(0);
    CHECK(zero.write_bytes(cx::Bytes{}));
    auto no_prefix = zero.write_length_prefixed(cx::Bytes{});
    CHECK(!no_prefix);
    check_error(no_prefix.error(), cx::BinaryErrorKind::insufficient_bytes, 0);

    std::array<std::byte, 128> large{};
    large.fill(std::byte{0xa5});
    cx::ByteWriter exact(130);
    CHECK(exact.write_length_prefixed(large));
    CHECK(exact.size() == 130);
    CHECK(exact.bytes()[0] == std::byte{0x80});
    CHECK(exact.bytes()[1] == std::byte{0x01});
    cx::ByteCursor reader(exact.bytes());
    auto view = reader.read_length_prefixed();
    CHECK(view && view->size() == large.size());
    CHECK((*view)[127] == std::byte{0xa5});
    CHECK(reader.empty());
    cx::ByteWriter insufficient(129);
    auto rejected_large = insufficient.write_length_prefixed(large);
    CHECK(!rejected_large);
    CHECK(insufficient.size() == 0);
}

} // namespace

int main() {
    test_integers();
    test_varints();
    test_subviews();
    test_writer();
    test_payload_bound();
    std::puts("instrumentation: real bounded transactional binary writer and nested cursor payload offsets");
}
