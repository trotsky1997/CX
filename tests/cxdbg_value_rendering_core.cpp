// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_value_rendering_core.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <variant>

using namespace cx::debug;

namespace {
const Value& field(const Value& value, const std::string& name) {
    assert(value.kind() == ValueKind::aggregate);
    assert(value.children());
    for (const auto& child : *value.children())
        if (child.name() == name) return child;
    assert(false && "Missing field");
    return value;
}

void expect_state(const Value& value, const std::string& state) {
    assert(std::get<std::string>(field(value, "state").data()) == state);
}

TaggedLayout result_layout() {
    TaggedLayout l;
    l.object_size = 5;
    l.tag_size = 1;
    l.first = TaggedCase{0, "Ok", CaseKind::scalar,
                         {ScalarKind::signed_integer, 1, 4}};
    l.second = TaggedCase{1, "Err", CaseKind::scalar,
                          {ScalarKind::unsigned_integer, 1, 4}};
    return l;
}

void test_result() {
    auto l = result_layout();
    const std::array<std::byte, 5> bytes{std::byte{0}, std::byte{0xfe},
        std::byte{0xff}, std::byte{0xff}, std::byte{0xff}};
    auto value = render_tagged_scalar("result", l, {bytes, {}});
    expect_state(value, "available");
    assert(std::get<std::string>(field(value, "case").data()) == "Ok");
    assert(std::get<std::int64_t>(field(value, "value").data()) == -2);

    auto err = bytes;
    err[0] = std::byte{1};
    value = render_tagged_scalar("result", l, {err, {}});
    assert(std::get<std::uint64_t>(field(value, "value").data()) == 0xfffffffeULL);
    err[0] = std::byte{9};
    value = render_tagged_scalar("result", l, {err, {}});
    expect_state(value, "unavailable");
    assert(field(value, "value").reason() == "Unknown tag");
}

void test_optional_and_capture_states() {
    auto l = result_layout();
    l.first = TaggedCase{0, "None", CaseKind::empty, {}};
    l.second = TaggedCase{1, "Some", CaseKind::scalar,
                          {ScalarKind::unsigned_integer, 1, 4}};
    std::array<std::byte, 5> bytes{std::byte{0}, std::byte{7},
        std::byte{0}, std::byte{0}, std::byte{0}};
    auto value = render_tagged_scalar("option", l, {std::span(bytes).first(1), {}});
    expect_state(value, "empty");
    assert(value.children()->size() == 3);
    bytes[0] = std::byte{1};
    value = render_tagged_scalar("option", l, {std::span(bytes).first(2), {}});
    expect_state(value, "partial");
    assert(field(value, "value").kind() == ValueKind::unavailable);

    const std::array<ByteState, 5> states{ByteState::available,
        ByteState::optimized_out, ByteState::optimized_out,
        ByteState::optimized_out, ByteState::optimized_out};
    value = render_tagged_scalar("option", l, {bytes, states});
    expect_state(value, "optimized-out");
    assert(field(value, "value").kind() == ValueKind::optimized_out);
    value = render_tagged_scalar("option", l, {{}, {}});
    expect_state(value, "unavailable");
    assert(field(value, "tag").kind() == ValueKind::unavailable);

    const std::array<ByteState, 1> hidden{ByteState::optimized_out};
    value = render_tagged_scalar("option", l, {bytes, hidden});
    expect_state(value, "optimized-out");
    assert(field(value, "tag").kind() == ValueKind::optimized_out);
    const std::array<ByteState, 5> mixed_missing{ByteState::available,
        ByteState::optimized_out, ByteState::unavailable,
        ByteState::optimized_out, ByteState::optimized_out};
    value = render_tagged_scalar("option", l, {bytes, mixed_missing});
    expect_state(value, "unavailable");
    assert(field(value, "value").kind() == ValueKind::unavailable);
    value = render_tagged_scalar("option", l, {std::span(bytes).first(2), states});
    expect_state(value, "unavailable"); // short capture leaves remaining bytes unknown
    assert(field(value, "value").kind() == ValueKind::unavailable);
    const std::array<ByteState, 5> partial_mixed{ByteState::available,
        ByteState::available, ByteState::optimized_out,
        ByteState::unavailable, ByteState::optimized_out};
    value = render_tagged_scalar("option", l, {bytes, partial_mixed});
    expect_state(value, "partial");
    assert(field(value, "value").kind() == ValueKind::unavailable);
    const std::array<ByteState, 1> tag_only{ByteState::available};
    value = render_tagged_scalar("option", l, {bytes, tag_only});
    expect_state(value, "unavailable");
}

void test_layout_and_endianness() {
    auto l = result_layout();
    l.byte_order = ByteOrder::big;
    l.first->scalar = {ScalarKind::signed_integer, 1, 2};
    const std::array<std::byte, 5> bytes{std::byte{0}, std::byte{0x80},
        std::byte{0}, std::byte{0}, std::byte{0}};
    auto value = render_tagged_scalar("x", l, {bytes, {}});
    assert(std::get<std::int64_t>(field(value, "value").data()) == -32768);
    l.first->scalar.offset = std::numeric_limits<std::size_t>::max();
    value = render_tagged_scalar("x", l, {bytes, {}});
    expect_state(value, "unavailable");
    assert(field(value, "value").reason() == "Invalid tagged layout");
    l = result_layout();
    l.second->tag = l.first->tag;
    value = render_tagged_scalar("x", l, {bytes, {}});
    expect_state(value, "unavailable");
    l = result_layout();
    l.tag_size = 0;
    value = render_tagged_scalar("x", l, {bytes, {}});
    expect_state(value, "unavailable");
}

void test_scalar_kinds() {
    auto l = result_layout();
    l.first->scalar = {ScalarKind::boolean, 1, 1};
    std::array<std::byte, 5> bytes{std::byte{0}, std::byte{1},
        std::byte{0}, std::byte{0}, std::byte{0}};
    auto value = render_tagged_scalar("x", l, {bytes, {}});
    assert(std::get<bool>(field(value, "value").data()));
    bytes[1] = std::byte{2};
    value = render_tagged_scalar("x", l, {bytes, {}});
    expect_state(value, "unavailable");
    if constexpr (sizeof(float) == 4 && std::numeric_limits<float>::is_iec559) {
        l.first->scalar = {ScalarKind::floating, 1, 4};
        bytes = {std::byte{0}, std::byte{0}, std::byte{0},
                 std::byte{0x80}, std::byte{0x3f}};
        value = render_tagged_scalar("x", l, {bytes, {}});
        assert(std::get<double>(field(value, "value").data()) == 1.0);
    }
    l.first->kind = CaseKind::optimized_out;
    value = render_tagged_scalar("x", l, {bytes, {}});
    expect_state(value, "optimized-out");
    assert(field(value, "value").kind() == ValueKind::optimized_out);
}

void test_wide_tag_and_integer() {
    TaggedLayout l;
    l.object_size = 16;
    l.tag_size = 8;
    l.byte_order = ByteOrder::big;
    l.first = TaggedCase{0x100, "Wide", CaseKind::scalar,
                         {ScalarKind::signed_integer, 8, 8}};
    std::array<std::byte, 16> bytes{};
    bytes[6] = std::byte{1};
    bytes[8] = std::byte{0x80};
    auto value = render_tagged_scalar("x", l, {bytes, {}});
    expect_state(value, "available");
    assert(std::get<std::int64_t>(field(value, "value").data()) ==
           std::numeric_limits<std::int64_t>::min());
}
} // namespace

int main() {
    test_result();
    test_optional_and_capture_states();
    test_layout_and_endianness();
    test_scalar_kinds();
    test_wide_tag_and_integer();
}
