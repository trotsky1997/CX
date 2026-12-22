// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <cx/core/owned_text.hpp>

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
// Static API, ABI, Ownership, Mutation, and Exception Contracts
// ============================================================================

// Existing Error / TextError / Result ABI preserved unchanged.
static_assert(sizeof(cx::Error) == 2);
static_assert(std::is_trivially_copyable_v<cx::TextError>);
static_assert(std::is_standard_layout_v<cx::TextError>);
static_assert(std::same_as<cx::Result<cx::Text, cx::TextError>,
                           std::expected<cx::Text, cx::TextError>>);

// No unchecked public constructors or implicit conversions.
static_assert(std::is_default_constructible_v<cx::Text>);
static_assert(std::is_nothrow_default_constructible_v<cx::Text>);
static_assert(std::is_copy_constructible_v<cx::Text>);
static_assert(std::is_copy_assignable_v<cx::Text>);
static_assert(std::is_nothrow_move_constructible_v<cx::Text>);
static_assert(std::is_nothrow_move_assignable_v<cx::Text>);
static_assert(!std::is_constructible_v<cx::Text, std::string>);
static_assert(!std::is_constructible_v<cx::Text, const std::string &>);
static_assert(!std::is_constructible_v<cx::Text, std::string &&>);
static_assert(!std::is_constructible_v<cx::Text, std::string_view>);
static_assert(!std::is_constructible_v<cx::Text, const char *>);
static_assert(!std::is_constructible_v<cx::Text, cx::Bytes>);
static_assert(!std::is_constructible_v<cx::Text, std::nullptr_t>);
static_assert(!std::is_convertible_v<cx::Text, std::string>);
static_assert(!std::is_convertible_v<cx::Text, std::string_view>);

// Lvalue-only borrowing accessors; rvalues (including const rvalues) deleted.
template <class T>
concept can_call_utf8 = requires(T &&t) { std::forward<T>(t).utf8(); };
template <class T>
concept can_call_view = requires(T &&t) { std::forward<T>(t).view(); };
template <class T>
concept can_call_from_utf8 = requires(T &&v) { cx::Text::from_utf8(std::forward<T>(v)); };

static_assert(can_call_utf8<cx::Text &>);
static_assert(can_call_utf8<const cx::Text &>);
static_assert(!can_call_utf8<cx::Text>);
static_assert(!can_call_utf8<cx::Text &&>);
static_assert(!can_call_utf8<const cx::Text>);
static_assert(!can_call_utf8<const cx::Text &&>);

static_assert(can_call_view<cx::Text &>);
static_assert(can_call_view<const cx::Text &>);
static_assert(!can_call_view<cx::Text>);
static_assert(!can_call_view<cx::Text &&>);
static_assert(!can_call_view<const cx::Text>);
static_assert(!can_call_view<const cx::Text &&>);

static_assert(can_call_from_utf8<cx::Bytes>);
static_assert(can_call_from_utf8<cx::MutableBytes>);
static_assert(can_call_from_utf8<std::string_view>);
static_assert(can_call_from_utf8<const char (&)[4]>);
static_assert(can_call_from_utf8<std::string>);
static_assert(!can_call_from_utf8<std::nullptr_t>);

// Result<Text, TextError> does NOT imply noexcept on allocating factories.
static_assert(!noexcept(cx::Text::from_utf8(cx::Bytes{})));
static_assert(!noexcept(cx::Text::from_utf8(std::string_view{})));
static_assert(noexcept(std::declval<const cx::Text &>().utf8()));
static_assert(noexcept(std::declval<const cx::Text &>().view()));
static_assert(noexcept(std::declval<const cx::Text &>().byte_size()));
static_assert(noexcept(std::declval<const cx::Text &>().empty()));
static_assert(noexcept(std::declval<const cx::Text &>().code_points()));

std::vector<std::byte> to_bytes(std::string_view sv) {
    std::vector<std::byte> out;
    out.reserve(sv.size());
    for (std::size_t i = 0; i < sv.size(); ++i)
        out.push_back(static_cast<std::byte>(static_cast<unsigned char>(sv[i])));
    return out;
}

cx::TextError make_detached_error_from_ephemeral_buffer() {
    std::string temp("ok\0\xED\xA0\x80tail", 10);
    const std::vector<std::byte> raw = to_bytes(temp);
    const auto res = cx::Text::from_utf8(cx::Bytes(raw));
    // Overwrite local buffer before returning the owning TextError.
    for (char &c : temp)
        c = 'X';
    if (!res)
        return res.error();
    fail("expected invalid surrogate failure", __LINE__);
}

void test_empty_multilingual_and_embedded_nul(std::uint64_t &checks) {
    // Default-constructed empty owner.
    const cx::Text empty_default{};
    CHECK(empty_default.empty());
    CHECK(empty_default.byte_size() == 0);
    CHECK(empty_default.code_points() == 0);
    CHECK(empty_default.utf8().empty());
    const auto empty_view = empty_default.view();
    if (!empty_view) {
        fail("empty_default.view() failed", __LINE__);
        return;
    }
    CHECK(empty_view->empty());
    CHECK(empty_view->code_points() == 0);

    // Empty factories via Bytes and string_view match default owner.
    const auto empty_from_bytes = cx::Text::from_utf8(cx::Bytes{});
    const auto empty_from_sv = cx::Text::from_utf8(std::string_view{});
    if (!empty_from_bytes || !empty_from_sv) {
        fail("empty from_utf8 failed", __LINE__);
        return;
    }
    CHECK(*empty_from_bytes == empty_default);
    CHECK(*empty_from_sv == empty_default);

    // Multilingual + embedded NUL + 1/2/3/4-byte scalars + ZWJ emoji sequence:
    // "\0" (1) + "Caf\xC3\xA9" (5, 4 cps) + "\0" (1) + "你好" (6, 2 cps) +
    // ZWJ family (18, 5 cps) + "\0" (1) = 32 bytes, 14 code points.
    const std::string sample(
        "\0Caf\xC3\xA9\0\xE4\xBD\xA0\xE5\xA5\xBD"
        "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7\0",
        32);
    std::vector<std::byte> raw = to_bytes(sample);

    const auto from_b = cx::Text::from_utf8(cx::Bytes(raw));
    const auto from_s = cx::Text::from_utf8(sample);
    // Mutate source byte buffer immediately to prove Text owns independent storage.
    raw[0] = std::byte{0xFF};
    raw[1] = std::byte{0xFF};

    if (!from_b || !from_s) {
        fail("valid multilingual from_utf8 failed", __LINE__);
        return;
    }
    const cx::Text &tb = *from_b;
    const cx::Text &ts = *from_s;
    CHECK(tb == ts);
    CHECK(!tb.empty());
    CHECK(tb.byte_size() == 32);
    CHECK(tb.code_points() == 14);
    CHECK(tb.utf8() == sample);
    CHECK(tb.utf8()[0] == '\0');
    CHECK(tb.utf8()[31] == '\0');

    // Checked borrowed TextView accessor + slicing through borrowed view.
    const auto tv = tb.view();
    if (!tv) {
        fail("tb.view() failed", __LINE__);
        return;
    }
    CHECK(tv->byte_size() == 32);
    CHECK(tv->code_points() == 14);
    const auto cafe = tv->slice_bytes(1, 5);
    if (!cafe) {
        fail("cafe slice failed", __LINE__);
        return;
    }
    CHECK(cafe->utf8() == "Caf\xC3\xA9");
    CHECK(cafe->code_points() == 4);

    // No normalization: NFC != NFD.
    const auto nfc = cx::Text::from_utf8("Caf\xC3\xA9");
    const auto nfd = cx::Text::from_utf8("Cafe\xCC\x81");
    if (!nfc || !nfd) {
        fail("nfc/nfd from_utf8 failed", __LINE__);
        return;
    }
    CHECK(*nfc != *nfd);
    CHECK(nfc->code_points() == 4);
    CHECK(nfd->code_points() == 5);

    // Unsigned byte (Unicode scalar) ordering: 'Z' < U+0080.
    const auto tz = cx::Text::from_utf8("Z");
    const auto tu = cx::Text::from_utf8("\xC2\x80");
    if (!tz || !tu) {
        fail("ordering from_utf8 failed", __LINE__);
        return;
    }
    CHECK(*tz < *tu);
    CHECK((*tz <=> *tu) == std::strong_ordering::less);
}

void test_invalid_utf8_and_error_lifetime(std::uint64_t &checks) {
    struct BadCase {
        std::string bytes;
        std::size_t expected_offset;
    };
    const std::vector<BadCase> cases = {
        {"\x80", 0},                                      // lone continuation
        {"ok\xC0\x80", 2},                                // overlong 2-byte
        {std::string("a\0\xE0\x9F\xBF", 5), 2},           // overlong 3-byte after embedded NUL
        {"\xC3\xA9\xED\xA0\x80", 2},                      // UTF-16 surrogate U+D800
        {"\xE4\xB8\xAD\xF4\x90\x80\x80", 3},              // > U+10FFFF
        {"\xF0\x9F\x98\x80\xF5\x80\x80\x80", 4},          // invalid lead 0xF5
        {"hi\xE2\x82", 2},                                // truncated 3-byte
        {"hi\xF0\x9F\x98", 2},                            // truncated 4-byte
    };

    for (const auto &c : cases) {
        const std::vector<std::byte> raw = to_bytes(c.bytes);
        const auto rb = cx::Text::from_utf8(cx::Bytes(raw));
        const auto rs = cx::Text::from_utf8(c.bytes);
        if (rb || rs) {
            fail("expected invalid utf8 rejection", __LINE__);
            return;
        }
        ++checks;
        CHECK(rb.error() == rs.error());
        CHECK(rb.error().kind() == cx::TextErrorCode::invalid_utf8);
        CHECK(rb.error().code() == "cx.text.invalid_utf8");
        CHECK(rb.error().domain() == "cx.text");
        CHECK(rb.error().byte_offset() == c.expected_offset);
    }

    // Owning TextError outlives the destroyed/overwritten input buffer.
    const cx::TextError detached = make_detached_error_from_ephemeral_buffer();
    CHECK(detached.kind() == cx::TextErrorCode::invalid_utf8);
    CHECK(detached.code() == "cx.text.invalid_utf8");
    CHECK(detached.domain() == "cx.text");
    CHECK(detached.byte_offset() == 3);
}

void test_copy_move_and_moved_from_invariants(std::uint64_t &checks) {
    const std::string payload("hello\0\xE4\xB8\x96\xE7\x95\x8C\xF0\x9F\x9A\x80", 16);
    auto orig_res = cx::Text::from_utf8(payload);
    if (!orig_res) {
        fail("orig from_utf8 failed", __LINE__);
        return;
    }
    cx::Text orig = std::move(*orig_res);

    // Copy construction and copy assignment preserve value and independence.
    cx::Text copied(orig);
    CHECK(copied == orig);
    CHECK(copied.utf8() == payload);
    CHECK(copied.code_points() == 9);

    cx::Text copy_assigned;
    copy_assigned = orig;
    CHECK(copy_assigned == orig);
    CHECK(copy_assigned.utf8() == payload);

    // Move construction: destination gets exact bytes; moved-from source is explicitly empty & valid UTF-8.
    cx::Text move_dst(std::move(copied));
    CHECK(move_dst.utf8() == payload);
    CHECK(move_dst.byte_size() == 16);
    CHECK(move_dst.code_points() == 9);
#ifndef CX_OWNED_TEXT_STRICT_TEST
    // In ordinary C++23, directly verify the moved-from source is explicitly empty and valid UTF-8.
    // Under CXC Strict, reading a moved-from owner before reinitialization is intentionally rejected (CX2002).
    CHECK(copied.empty());
    CHECK(copied.byte_size() == 0);
    CHECK(copied.code_points() == 0);
    CHECK(copied.utf8().empty());
    const auto moved_from_view = copied.view();
    if (!moved_from_view) {
        fail("moved-from view failed", __LINE__);
        return;
    }
    CHECK(moved_from_view->empty());
#endif

    // Move assignment: replaces destination, explicitly empties moved-from source.
    auto other_res = cx::Text::from_utf8("initial");
    if (!other_res) {
        fail("other from_utf8 failed", __LINE__);
        return;
    }
    cx::Text move_assign_dst = std::move(*other_res);
    move_assign_dst = std::move(copy_assigned);
    CHECK(move_assign_dst.utf8() == payload);
#ifndef CX_OWNED_TEXT_STRICT_TEST
    CHECK(copy_assigned.empty());
    CHECK(copy_assigned.byte_size() == 0);
    CHECK(copy_assigned.code_points() == 0);
#endif

    // Reassigning a moved-from owner restores normal ownership cleanly in both ordinary and Strict modes.
    copied = move_assign_dst;
    CHECK(copied.utf8() == payload);
    CHECK(copied.code_points() == 9);

#ifndef CX_OWNED_TEXT_STRICT_TEST
    // Self-move assignment keeps owner intact and valid UTF-8.
    cx::Text &self_ref = move_dst;
    move_dst = std::move(self_ref);
    CHECK(move_dst.utf8() == payload);
    CHECK(move_dst.code_points() == 9);
#endif
}

} // namespace

int main() {
    std::uint64_t checks = 0;
    test_empty_multilingual_and_embedded_nul(checks);
    test_invalid_utf8_and_error_lifetime(checks);
    test_copy_move_and_moved_from_invariants(checks);
    std::cout << "PASS core_owned_text checks=" << checks << '\n';
    return 0;
}
