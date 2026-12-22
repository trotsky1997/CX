// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <cx/core.hpp>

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
// 1. Static ABI, Trait, Type, Constexpr, and Noexcept Contracts
// ============================================================================

// Preserve existing cx::Error and cx::Result ABI.
static_assert(std::is_trivially_copyable_v<cx::Error>);
static_assert(std::is_standard_layout_v<cx::Error>);
static_assert(sizeof(cx::Error) == 2);
static_assert(std::same_as<cx::Result<int>, std::expected<int, cx::Error>>);
static_assert(std::same_as<cx::Result<void>, std::expected<void, cx::Error>>);
static_assert(
    std::same_as<cx::Result<cx::TextView, cx::TextError>, std::expected<cx::TextView, cx::TextError>>);

// Byte view aliases.
static_assert(std::same_as<cx::Bytes, std::span<const std::byte>>);
static_assert(std::same_as<cx::MutableBytes, std::span<std::byte>>);
static_assert(std::convertible_to<cx::MutableBytes, cx::Bytes>);
static_assert(!std::convertible_to<cx::Bytes, cx::MutableBytes>);

// TextError ownership, fixed-size, and non-string contracts.
static_assert(!std::is_default_constructible_v<cx::TextError>);
static_assert(std::is_trivially_copyable_v<cx::TextError>);
static_assert(std::is_standard_layout_v<cx::TextError>);
static_assert(sizeof(cx::TextError) <= 2 * sizeof(std::size_t));
static_assert(!std::is_constructible_v<cx::TextError, const char *>);
static_assert(!std::is_constructible_v<cx::TextError, std::string_view>);
static_assert(!std::is_constructible_v<cx::TextError, std::string>);
static_assert(!std::is_constructible_v<cx::TextError, cx::TextErrorCode, const char *>);

// TextView representation, construction, and non-mutation contracts.
static_assert(std::is_default_constructible_v<cx::TextView>);
static_assert(std::is_nothrow_default_constructible_v<cx::TextView>);
static_assert(std::is_trivially_copyable_v<cx::TextView>);
static_assert(sizeof(cx::TextView) == sizeof(std::string_view));
static_assert(!std::is_constructible_v<cx::TextView, std::string_view>);
static_assert(!std::is_constructible_v<cx::TextView, const char *>);
static_assert(!std::is_constructible_v<cx::TextView, std::string>);
static_assert(!std::is_constructible_v<cx::TextView, const std::string &>);
static_assert(!std::is_constructible_v<cx::TextView, std::string &&>);
static_assert(!std::is_constructible_v<cx::TextView, const std::string &&>);
static_assert(!std::is_constructible_v<cx::TextView, std::nullptr_t>);
static_assert(!std::is_convertible_v<cx::TextView, std::string_view>);

// Ownership / callability constraints on TextView::check.
template <class T>
concept can_check_text = requires(T &&v) { cx::TextView::check(std::forward<T>(v)); };

struct CustomOwningString {
    std::string data;
    operator std::string_view() const noexcept { return data; }
};

static_assert(can_check_text<std::string_view>);
static_assert(can_check_text<std::string_view &>);
static_assert(can_check_text<const std::string_view &>);
static_assert(can_check_text<const std::string_view>);
static_assert(can_check_text<const char (&)[6]>);
static_assert(can_check_text<const char *>);
static_assert(can_check_text<std::string &>);
static_assert(can_check_text<const std::string &>);
static_assert(!can_check_text<std::string>);
static_assert(!can_check_text<std::string &&>);
static_assert(!can_check_text<const std::string>);
static_assert(!can_check_text<const std::string &&>);
static_assert(!can_check_text<CustomOwningString>);
static_assert(!can_check_text<const CustomOwningString>);
static_assert(!can_check_text<std::nullptr_t>);

// Constraint checks on slice_bytes.
template <class Off, class Cnt>
concept can_slice_bytes =
    requires(cx::TextView tv, Off o, Cnt c) { tv.slice_bytes(o, c); };

static_assert(can_slice_bytes<std::size_t, std::size_t>);
static_assert(can_slice_bytes<int, int>);
static_assert(can_slice_bytes<cx::Bounded<int, 0, 10>, cx::Bounded<std::size_t, 0, 10>>);
static_assert(!can_slice_bytes<bool, int>);
static_assert(!can_slice_bytes<int, bool>);
static_assert(!can_slice_bytes<char, int>);
static_assert(!can_slice_bytes<double, int>);

// noexcept guarantees.
static_assert(noexcept(cx::TextView::check(std::string_view{})));
static_assert(noexcept(std::declval<const cx::TextView &>().utf8()));
static_assert(noexcept(std::declval<const cx::TextView &>().byte_size()));
static_assert(noexcept(std::declval<const cx::TextView &>().empty()));
static_assert(noexcept(std::declval<const cx::TextView &>().code_points()));
static_assert(noexcept(std::declval<const cx::TextView &>().slice_bytes(std::size_t{0}, std::size_t{0})));
static_assert(noexcept(std::declval<const cx::TextView &>() == std::declval<const cx::TextView &>()));
static_assert(noexcept(std::declval<const cx::TextView &>() <=> std::declval<const cx::TextView &>()));
static_assert(noexcept(cx::TextError::invalid_utf8(0, cx::TextOperation::text_check)));
static_assert(noexcept(std::declval<const cx::TextError &>().kind()));
static_assert(noexcept(std::declval<const cx::TextError &>().operation_id()));
static_assert(noexcept(std::declval<const cx::TextError &>().byte_offset()));
static_assert(noexcept(std::declval<const cx::TextError &>().code()));
static_assert(noexcept(std::declval<const cx::TextError &>().domain()));
static_assert(noexcept(std::declval<const cx::TextError &>().operation()));

// Full constexpr validation & slicing checks.
constexpr bool run_constexpr_checks() {
    // Default empty TextView.
    constexpr cx::TextView empty_default{};
    if (!empty_default.empty() || empty_default.byte_size() != 0 ||
        empty_default.code_points() != 0 || !empty_default.utf8().empty())
        return false;

    // Checked empty view matches default view.
    const auto empty_checked = cx::TextView::check(std::string_view{});
    if (!empty_checked || *empty_checked != empty_default)
        return false;
    const auto empty_slice = empty_checked->slice_bytes(0, 0);
    if (!empty_slice || !empty_slice->empty())
        return false;
    const auto empty_oob = empty_checked->slice_bytes(0, 1);
    if (empty_oob || empty_oob.error().kind() != cx::TextErrorCode::out_of_range ||
        empty_oob.error().code() != "cx.text.out_of_range" ||
        empty_oob.error().byte_offset() != 0)
        return false;

    // Valid mixed 1-, 2-, 3-, 4-byte + embedded NUL string:
    // "A" (1) + "\0" (1) + "é" U+00E9 (2) + "中" U+4E2D (3) + "😀" U+1F600 (4) = 11 bytes, 5 code points.
    constexpr char raw[] = {
        'A', '\0',
        static_cast<char>(0xC3), static_cast<char>(0xA9),
        static_cast<char>(0xE4), static_cast<char>(0xB8), static_cast<char>(0xAD),
        static_cast<char>(0xF0), static_cast<char>(0x9F), static_cast<char>(0x98),
        static_cast<char>(0x80),
    };
    const std::string_view sv(raw, sizeof(raw));
    const auto tv = cx::TextView::check(sv);
    if (!tv || tv->byte_size() != 11 || tv->code_points() != 5 || tv->utf8() != sv)
        return false;

    // Valid boundary slices & tail empty slice.
    const auto s_mid = tv->slice_bytes(2, 5); // "é中"
    if (!s_mid || s_mid->byte_size() != 5 || s_mid->code_points() != 2)
        return false;
    const auto s_tail = tv->slice_bytes(11, 0);
    if (!s_tail || !s_tail->empty() || s_tail->code_points() != 0)
        return false;

    // Split multibyte start and end.
    const auto bad_start = tv->slice_bytes(3, 4);
    if (bad_start || bad_start.error().kind() != cx::TextErrorCode::invalid_boundary ||
        bad_start.error().code() != "cx.text.invalid_boundary" ||
        bad_start.error().byte_offset() != 3 ||
        bad_start.error().operation_id() != cx::TextOperation::text_slice_bytes ||
        bad_start.error().operation() != "TextView::slice_bytes")
        return false;
    const auto bad_end = tv->slice_bytes(2, 6);
    if (bad_end || bad_end.error().kind() != cx::TextErrorCode::invalid_boundary ||
        bad_end.error().byte_offset() != 8)
        return false;

    // Invalid UTF-8 error in constexpr.
    constexpr char bad_utf8[] = {'o', 'k', static_cast<char>(0xED), static_cast<char>(0xA0),
                                 static_cast<char>(0x80)};
    const auto bad_res = cx::TextView::check(std::string_view(bad_utf8, sizeof(bad_utf8)));
    if (bad_res || bad_res.error().kind() != cx::TextErrorCode::invalid_utf8 ||
        bad_res.error().code() != "cx.text.invalid_utf8" ||
        bad_res.error().domain() != "cx.text" ||
        bad_res.error().operation_id() != cx::TextOperation::text_check ||
        bad_res.error().operation() != "TextView::check" ||
        bad_res.error().byte_offset() != 2)
        return false;

    // Unsigned byte ordering (Unicode scalar order): 'Z' (0x5A) < U+0080 (0xC2 0x80).
    constexpr char u0080[] = {static_cast<char>(0xC2), static_cast<char>(0x80)};
    const auto tz = cx::TextView::check("Z");
    const auto tu = cx::TextView::check(std::string_view(u0080, 2));
    if (!tz || !tu || !(*tz < *tu) || !((*tz <=> *tu) == std::strong_ordering::less))
        return false;

    // Constexpr Bytes & MutableBytes with embedded NUL.
    std::array<std::byte, 4> buf{std::byte{0x01}, std::byte{0x00}, std::byte{0x7F}, std::byte{0xFF}};
    cx::MutableBytes mb(buf);
    mb[1] = std::byte{0x00};
    cx::Bytes b = mb;
    const auto b_slice = cx::slice(b, 1, 2);
    if (!b_slice || b_slice->size() != 2 || (*b_slice)[0] != std::byte{0x00} ||
        (*b_slice)[1] != std::byte{0x7F})
        return false;

    return true;
}

static_assert(run_constexpr_checks());

// ============================================================================
// 2. Independent UTF-8 Reference Oracle (Bit-Decoding Scalar Value Decoder)
// ============================================================================

struct OracleResult {
    bool valid;
    std::size_t first_invalid_offset;
    std::size_t code_points;
};

// Independent bit-level UTF-8 decoder checking RFC 3629 scalar-value rules
// directly by reconstructing the code point and verifying minimal encoding,
// non-surrogate, and <= U+10FFFF.
OracleResult oracle_validate_utf8(std::string_view sv) {
    std::size_t i = 0;
    std::size_t cps = 0;
    const std::size_t n = sv.size();
    while (i < n) {
        const auto b0 = static_cast<std::uint32_t>(static_cast<unsigned char>(sv[i]));
        if ((b0 & 0x80u) == 0u) {
            ++i;
            ++cps;
            continue;
        }
        std::size_t width = 0;
        std::uint32_t cp = 0;
        std::uint32_t min_cp = 0;
        if ((b0 & 0xE0u) == 0xC0u) {
            width = 2;
            cp = b0 & 0x1Fu;
            min_cp = 0x80u;
        } else if ((b0 & 0xF0u) == 0xE0u) {
            width = 3;
            cp = b0 & 0x0Fu;
            min_cp = 0x800u;
        } else if ((b0 & 0xF8u) == 0xF0u) {
            width = 4;
            cp = b0 & 0x07u;
            min_cp = 0x10000u;
        } else {
            return {false, i, cps};
        }
        if (n - i < width)
            return {false, i, cps};
        for (std::size_t k = 1; k < width; ++k) {
            const auto bk = static_cast<std::uint32_t>(static_cast<unsigned char>(sv[i + k]));
            if ((bk & 0xC0u) != 0x80u)
                return {false, i, cps};
            cp = (cp << 6u) | (bk & 0x3Fu);
        }
        if (cp < min_cp || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu))
            return {false, i, cps};
        i += width;
        ++cps;
    }
    return {true, n, cps};
}

std::string encode_code_point_raw(std::uint32_t cp) {
    std::string out;
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
    return out;
}

void verify_against_oracle(std::string_view sv, std::uint64_t &checks) {
    const OracleResult expected = oracle_validate_utf8(sv);
    const auto actual = cx::TextView::check(sv);
    if (expected.valid) {
        CHECK(actual.has_value());
        CHECK(actual->utf8() == sv);
        CHECK(actual->byte_size() == sv.size());
        CHECK(actual->empty() == sv.empty());
        CHECK(actual->code_points() == expected.code_points);
    } else {
        CHECK(!actual.has_value());
        CHECK(actual.error().kind() == cx::TextErrorCode::invalid_utf8);
        CHECK(actual.error().code() == "cx.text.invalid_utf8");
        CHECK(actual.error().domain() == "cx.text");
        CHECK(actual.error().operation_id() == cx::TextOperation::text_check);
        CHECK(actual.error().operation() == "TextView::check");
        CHECK(actual.error().byte_offset() == expected.first_invalid_offset);
        CHECK(actual.error().byte_offset() < sv.size());
        // The prefix up to byte_offset() must always be valid UTF-8.
        const auto prefix = cx::TextView::check(sv.substr(0, actual.error().byte_offset()));
        CHECK(prefix.has_value());
        CHECK(prefix->code_points() == expected.code_points);
    }
}

// ============================================================================
// 3. Test Groups
// ============================================================================

void test_byte_views(std::uint64_t &checks) {
    std::array<std::byte, 6> storage{
        std::byte{0x00}, std::byte{0x41}, std::byte{0x00},
        std::byte{0x7F}, std::byte{0x80}, std::byte{0xFF},
    };
    {
        cx::MutableBytes mb(storage);
        CHECK(mb.size() == 6);
        CHECK(mb[0] == std::byte{0x00});
        CHECK(mb[2] == std::byte{0x00});
        CHECK(mb[5] == std::byte{0xFF});
        mb[2] = std::byte{0x5A};
    }
    // Mutate through cx::try_at on MutableBytes (dedicated scope so borrow ends before next view).
    {
        cx::MutableBytes mb2(storage);
        auto cell = cx::try_at(mb2, 2);
        CHECK(cell.has_value());
        CHECK(cell->get() == std::byte{0x5A});
        cell->get() = std::byte{0x5B};
    }
    cx::Bytes b(storage);
    CHECK(b.size() == 6);
    CHECK(b[2] == std::byte{0x5B});
    CHECK(b[0] == std::byte{0x00}); // Embedded NUL preserved.

    // Checked slicing of Bytes.
    auto sub = cx::slice(b, 0, 3);
    CHECK(sub.has_value());
    CHECK(sub->size() == 3);
    CHECK((*sub)[0] == std::byte{0x00});
    CHECK((*sub)[1] == std::byte{0x41});
    CHECK((*sub)[2] == std::byte{0x5B});

    auto tail = cx::slice(b, 6, 0);
    CHECK(tail.has_value());
    CHECK(tail->empty());

    auto bad = cx::slice(b, 4, 3);
    CHECK(!bad.has_value());
    CHECK(bad.error().code() == "cx.core.out_of_range");

    // Checked slicing of MutableBytes in its own non-overlapping borrow scope.
    {
        std::array<std::byte, 4> mut_buf{
            std::byte{0x00}, std::byte{0x10}, std::byte{0x20}, std::byte{0x00},
        };
        cx::MutableBytes mb(mut_buf);
        auto msub = cx::slice(mb, 1, 2);
        CHECK(msub.has_value());
        CHECK(msub->size() == 2);
        (*msub)[0] = std::byte{0x11};
        CHECK(mut_buf[1] == std::byte{0x11});
    }

    // Empty byte views.
    cx::Bytes empty_b{};
    cx::MutableBytes empty_mb{};
    CHECK(empty_b.empty());
    CHECK(empty_mb.empty());
    CHECK(cx::slice(empty_b, 0, 0).has_value());
    CHECK(!cx::slice(empty_b, 0, 1).has_value());
}

void test_all_unicode_scalars_and_surrogates(std::uint64_t &checks) {
    // Validate ALL 1,112,064 legal Unicode scalar values (U+0000..U+D7FF, U+E000..U+10FFFF)
    // and reject ALL 2,048 UTF-16 surrogates (U+D800..U+DFFF).
    for (std::uint32_t cp = 0; cp <= 0x10FFFFu; ++cp) {
        const std::string bytes = encode_code_point_raw(cp);
        const auto res = cx::TextView::check(bytes);
        if (cp >= 0xD800u && cp <= 0xDFFFu) {
            CHECK(!res.has_value());
            CHECK(res.error().kind() == cx::TextErrorCode::invalid_utf8);
            CHECK(res.error().byte_offset() == 0);
        } else {
            CHECK(res.has_value());
            CHECK(res->byte_size() == bytes.size());
            CHECK(res->code_points() == 1);
            CHECK(res->utf8() == bytes);
        }
    }
}

void test_exhaustive_1_and_2_byte_and_bounded_3_4_byte(std::uint64_t &checks) {
    // Exhaustive 1-byte: all 256 values.
    char buf1[1]{};
    for (unsigned b0 = 0; b0 < 256u; ++b0) {
        buf1[0] = static_cast<char>(b0);
        verify_against_oracle(std::string_view(buf1, 1), checks);
    }

    // Exhaustive 2-byte: all 65,536 pairs.
    char buf2[2]{};
    for (unsigned b0 = 0; b0 < 256u; ++b0) {
        buf2[0] = static_cast<char>(b0);
        for (unsigned b1 = 0; b1 < 256u; ++b1) {
            buf2[1] = static_cast<char>(b1);
            verify_against_oracle(std::string_view(buf2, 2), checks);
        }
    }

    // Bounded 3-byte oracle sweep: all 256 b0 x all 256 b1 x key boundary b2 values.
    constexpr unsigned key_bytes[] = {0x00u, 0x41u, 0x7Fu, 0x80u, 0x8Fu, 0x90u,
                                      0x9Fu, 0xA0u, 0xBFu, 0xC0u, 0xC2u, 0xFFu};
    char buf3[3]{};
    for (unsigned b0 = 0; b0 < 256u; ++b0) {
        buf3[0] = static_cast<char>(b0);
        for (unsigned b1 = 0; b1 < 256u; ++b1) {
            buf3[1] = static_cast<char>(b1);
            for (unsigned b2 : key_bytes) {
                buf3[2] = static_cast<char>(b2);
                verify_against_oracle(std::string_view(buf3, 3), checks);
            }
        }
    }

    // Exhaustive b1 x b2 for critical 3-byte leads 0xE0 (overlong) and 0xED (surrogate).
    for (unsigned b0 : {0xE0u, 0xEDu}) {
        buf3[0] = static_cast<char>(b0);
        for (unsigned b1 = 0; b1 < 256u; ++b1) {
            buf3[1] = static_cast<char>(b1);
            for (unsigned b2 = 0; b2 < 256u; ++b2) {
                buf3[2] = static_cast<char>(b2);
                verify_against_oracle(std::string_view(buf3, 3), checks);
            }
        }
    }

    // Bounded 4-byte oracle sweep: all 256 b0 x all 256 b1 x boundary (b2, b3).
    constexpr unsigned b4_tail[] = {0x00u, 0x7Fu, 0x80u, 0xBFu, 0xC0u, 0xFFu};
    char buf4[4]{};
    for (unsigned b0 = 0; b0 < 256u; ++b0) {
        buf4[0] = static_cast<char>(b0);
        for (unsigned b1 = 0; b1 < 256u; ++b1) {
            buf4[1] = static_cast<char>(b1);
            for (unsigned b2 : b4_tail) {
                buf4[2] = static_cast<char>(b2);
                for (unsigned b3 : b4_tail) {
                    buf4[3] = static_cast<char>(b3);
                    verify_against_oracle(std::string_view(buf4, 4), checks);
                }
            }
        }
    }
}

void test_scalar_width_transitions_and_multilingual(std::uint64_t &checks) {
    // Explicit scalar-width transitions in a single sequence:
    // U+0000 (1) | U+007F (1) | U+0080 (2) | U+07FF (2) | U+0800 (3) | U+0FFF (3) |
    // U+1000 (3) | U+CFFF (3) | U+D000 (3) | U+D7FF (3) | U+E000 (3) | U+FEFF (3) |
    // U+FFFD (3) | U+FFFF (3) | U+10000 (4) | U+3FFFF (4) | U+40000 (4) |
    // U+FFFFF (4) | U+100000 (4) | U+10FFFF (4)
    constexpr std::uint32_t boundaries[] = {
        0x0000u,  0x007Fu,  0x0080u,  0x07FFu,   0x0800u,   0x0FFFu,   0x1000u,
        0xCFFFu,  0xD000u,  0xD7FFu,  0xE000u,   0xFEFFu,   0xFFFDu,   0xFFFFu,
        0x10000u, 0x3FFFFu, 0x40000u, 0xFFFFFu,  0x100000u, 0x10FFFFu,
    };
    std::string combined;
    std::vector<std::size_t> boundary_offsets;
    boundary_offsets.push_back(0);
    for (std::uint32_t cp : boundaries) {
        combined += encode_code_point_raw(cp);
        boundary_offsets.push_back(combined.size());
    }
    const auto tv = cx::TextView::check(combined);
    CHECK(tv.has_value());
    CHECK(tv->byte_size() == combined.size());
    CHECK(tv->code_points() == std::size(boundaries));
    CHECK(tv->utf8() == combined);

    // Every single scalar slice extracts cleanly and has code_points() == 1.
    for (std::size_t i = 0; i < std::size(boundaries); ++i) {
        const std::size_t off = boundary_offsets[i];
        const std::size_t len = boundary_offsets[i + 1] - off;
        const auto s = tv->slice_bytes(off, len);
        CHECK(s.has_value());
        CHECK(s->byte_size() == len);
        CHECK(s->code_points() == 1);
        CHECK(s->utf8() == std::string_view(combined).substr(off, len));
    }

    // Multilingual representative text (ASCII, Latin, Greek, Cyrillic, Arabic, Hebrew,
    // Devanagari, CJK, Kana, Hangul, Emoji):
    struct Sample {
        std::string bytes;
        std::size_t expected_bytes;
        std::size_t expected_cps;
    };
    const std::vector<Sample> samples = {
        {"hello, world!", 13, 13},
        // Café: 'C'(1) 'a'(1) 'f'(1) 'é'(2) = 5 bytes, 4 cps
        {"Caf\xC3\xA9", 5, 4},
        // NFD Café: 'C'(1) 'a'(1) 'f'(1) 'e'(1) U+0301(2) = 6 bytes, 5 cps (no normalization!)
        {"Cafe\xCC\x81", 6, 5},
        // Greek "αβγ": 3 x 2 = 6 bytes, 3 cps
        {"\xCE\xB1\xCE\xB2\xCE\xB3", 6, 3},
        // Cyrillic "Привет": 6 x 2 = 12 bytes, 6 cps
        {"\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82", 12, 6},
        // Arabic "سلام": 4 x 2 = 8 bytes, 4 cps
        {"\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85", 8, 4},
        // Hebrew "שלום": 4 x 2 = 8 bytes, 4 cps
        {"\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D", 8, 4},
        // Devanagari "नमस्ते": 6 code points (incl. virama) x 3 = 18 bytes, 6 cps
        {"\xE0\xA4\xA8\xE0\xA4\xAE\xE0\xA4\xB8\xE0\xA5\x8D\xE0\xA4\xA4\xE0\xA5\x87", 18, 6},
        // Chinese "你好世界": 4 x 3 = 12 bytes, 4 cps
        {"\xE4\xBD\xA0\xE5\xA5\xBD\xE4\xB8\x96\xE7\x95\x8C", 12, 4},
        // Japanese "東京🚀": 3 + 3 + 4 = 10 bytes, 3 cps
        {"\xE6\x9D\xB1\xE4\xBA\xAC\xF0\x9F\x9A\x80", 10, 3},
        // Korean "한글": 2 x 3 = 6 bytes, 2 cps
        {"\xED\x95\x9C\xEA\xB8\x80", 6, 2},
        // ZWJ family emoji: U+1F468 (4) + U+200D (3) + U+1F469 (4) + U+200D (3) + U+1F467 (4)
        // = 18 bytes, 5 code points (NOT 1 grapheme cluster!)
        {"\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7", 18, 5},
        // Regional indicator flag (2 code points, 8 bytes, NOT 1 grapheme).
        {"\xF0\x9F\x87\xAF\xF0\x9F\x87\xB5", 8, 2},
        // UTF-8 BOM preserved verbatim (3 bytes, 1 code point).
        {"\xEF\xBB\xBF" "ok", 5, 3},
    };
    for (const auto &s : samples) {
        const auto r = cx::TextView::check(s.bytes);
        CHECK(r.has_value());
        CHECK(r->byte_size() == s.expected_bytes);
        CHECK(r->code_points() == s.expected_cps);
        CHECK(r->utf8() == s.bytes);
    }

    // Verify no normalization: NFC != NFD.
    const auto nfc = cx::TextView::check("Caf\xC3\xA9");
    const auto nfd = cx::TextView::check("Cafe\xCC\x81");
    if (!nfc || !nfd) {
        fail("nfc/nfd check failed", __LINE__);
        return;
    }
    ++checks;
    CHECK(*nfc != *nfd);
    CHECK(nfc->code_points() == 4);
    CHECK(nfd->code_points() == 5);
}

void test_embedded_nul_and_ordering(std::uint64_t &checks) {
    const std::string with_nuls("\0a\0\0\xC3\xA9\0\xE4\xB8\xAD\0\xF0\x9F\x98\x80\0", 16);
    const auto tv = cx::TextView::check(with_nuls);
    CHECK(tv.has_value());
    CHECK(tv->byte_size() == 16);
    // 6 NULs + 'a' + 'é' + '中' + '😀' = 10 code points
    CHECK(tv->code_points() == 10);
    CHECK(tv->utf8() == with_nuls);
    CHECK(tv->utf8()[0] == '\0');
    CHECK(tv->utf8()[15] == '\0');

    const auto nul_only = tv->slice_bytes(2, 2);
    CHECK(nul_only.has_value());
    CHECK(nul_only->byte_size() == 2);
    CHECK(nul_only->code_points() == 2);
    CHECK(nul_only->utf8() == std::string_view("\0\0", 2));

    // Ordering includes embedded NUL and unsigned byte order (Unicode scalar order).
    const auto a_res = cx::TextView::check(std::string_view("a\0b", 3));
    const auto b_res = cx::TextView::check(std::string_view("a\0c", 3));
    const auto a_short_res = cx::TextView::check(std::string_view("a\0", 2));
    if (!a_res || !b_res || !a_short_res) {
        fail("ordering check failed", __LINE__);
        return;
    }
    ++checks;
    const cx::TextView a = *a_res;
    const cx::TextView b = *b_res;
    const cx::TextView a_short = *a_short_res;
    CHECK(a_short < a);
    CHECK(a < b);
    CHECK(b > a);
    CHECK(a == a);
    CHECK((a <=> b) == std::strong_ordering::less);
}

void test_malformed_truncated_and_precise_offsets(std::uint64_t &checks) {
    const std::vector<std::string> prefixes = {
        "",
        "a",
        std::string("\0", 1),
        "\xC3\xA9",                             // 2 bytes
        "\xE4\xB8\xAD",                         // 3 bytes
        "\xF0\x9F\x98\x80",                     // 4 bytes
        std::string("ok\0\xC3\xA9\xE4\xB8\xAD", 8), // 8 bytes mixed + NUL
    };

    const std::vector<std::string> bad_tails = {
        // Lone continuations
        "\x80",
        "\xBF",
        "\x80""abc",
        // Overlong 2-byte
        "\xC0\x80",
        "\xC0\xAF",
        "\xC1\xBF",
        // Truncated 2-byte
        "\xC2",
        "\xDF",
        // Malformed 2-byte continuation
        "\xC2\x00",
        "\xC2\x7F",
        "\xC2\xC0",
        "\xDF\xFF",
        // Overlong 3-byte
        "\xE0\x80\x80",
        "\xE0\x9F\xBF",
        // Surrogates (U+D800, U+DBFF, U+DC00, U+DFFF)
        "\xED\xA0\x80",
        "\xED\xAF\xBF",
        "\xED\xB0\x80",
        "\xED\xBF\xBF",
        // Truncated 3-byte
        "\xE0",
        "\xE0\xA0",
        "\xE1",
        "\xE1\x80",
        "\xED\x80",
        "\xEF\xBF",
        // Malformed 3-byte continuations
        "\xE1\x7F\x80",
        "\xE1\x80\x7F",
        "\xE1\x80\xC0",
        "\xE0\xA0\x20",
        // Overlong 4-byte
        "\xF0\x80\x80\x80",
        "\xF0\x8F\xBF\xBF",
        // > U+10FFFF
        "\xF4\x90\x80\x80",
        "\xF4\xBF\xBF\xBF",
        // Truncated 4-byte
        "\xF0",
        "\xF0\x90",
        "\xF0\x90\x80",
        "\xF4",
        "\xF4\x8F",
        "\xF4\x8F\xBF",
        // Malformed 4-byte continuations
        "\xF1\x7F\x80\x80",
        "\xF1\x80\x7F\x80",
        "\xF1\x80\x80\x7F",
        "\xF1\x80\x80\xC0",
        // Invalid leading bytes 0xF5..0xFF
        "\xF5\x80\x80\x80",
        "\xF8\x88\x80\x80\x80",
        "\xFC\x84\x80\x80\x80\x80",
        "\xFE",
        "\xFF",
    };

    for (const auto &prefix : prefixes) {
        const auto p_ok = cx::TextView::check(prefix);
        CHECK(p_ok.has_value());
        for (const auto &tail : bad_tails) {
            const std::string full = prefix + tail;
            const auto res = cx::TextView::check(full);
            CHECK(!res.has_value());
            CHECK(res.error().kind() == cx::TextErrorCode::invalid_utf8);
            CHECK(res.error().code() == "cx.text.invalid_utf8");
            CHECK(res.error().domain() == "cx.text");
            CHECK(res.error().operation_id() == cx::TextOperation::text_check);
            CHECK(res.error().operation() == "TextView::check");
            CHECK(res.error().byte_offset() == prefix.size());

            // Also test with valid ASCII suffix appended after the bad tail.
            const std::string full_with_suffix = full + "valid_suffix";
            const auto res2 = cx::TextView::check(full_with_suffix);
            CHECK(!res2.has_value());
            CHECK(res2.error().byte_offset() == prefix.size());
        }
    }
}

void test_slice_bounds_and_every_multibyte_split(std::uint64_t &checks) {
    // Mixed string:
    // [0]    'a'         (1 byte)
    // [1]    '\0'        (1 byte)
    // [2..4) "\xC3\xA9"  (2 bytes, non-boundary: 3)
    // [4..7) "\xE4\xB8\xAD" (3 bytes, non-boundaries: 5, 6)
    // [7..11) "\xF0\x9F\x98\x80" (4 bytes, non-boundaries: 8, 9, 10)
    // total = 11 bytes, valid boundaries = {0, 1, 2, 4, 7, 11}.
    const std::string raw("a\0\xC3\xA9\xE4\xB8\xAD\xF0\x9F\x98\x80", 11);
    const auto tv_res = cx::TextView::check(raw);
    if (!tv_res) {
        fail("tv_res.has_value()", __LINE__);
        return;
    }
    ++checks;
    const cx::TextView tv = *tv_res;

    auto is_boundary = [](std::size_t idx) {
        return idx == 0 || idx == 1 || idx == 2 || idx == 4 || idx == 7 || idx == 11;
    };

    // Exhaustive (off, cnt) across [0..13] x [0..13].
    for (std::size_t off = 0; off <= 13; ++off) {
        for (std::size_t cnt = 0; cnt <= 13; ++cnt) {
            const auto s = tv.slice_bytes(off, cnt);
            if (off > 11 || cnt > 11 - off) {
                CHECK(!s.has_value());
                CHECK(s.error().kind() == cx::TextErrorCode::out_of_range);
                CHECK(s.error().code() == "cx.text.out_of_range");
                CHECK(s.error().domain() == "cx.text");
                CHECK(s.error().operation_id() == cx::TextOperation::text_slice_bytes);
                CHECK(s.error().operation() == "TextView::slice_bytes");
                CHECK(s.error().byte_offset() == 11);
            } else if (!is_boundary(off)) {
                CHECK(!s.has_value());
                CHECK(s.error().kind() == cx::TextErrorCode::invalid_boundary);
                CHECK(s.error().code() == "cx.text.invalid_boundary");
                CHECK(s.error().byte_offset() == off);
            } else if (!is_boundary(off + cnt)) {
                CHECK(!s.has_value());
                CHECK(s.error().kind() == cx::TextErrorCode::invalid_boundary);
                CHECK(s.error().code() == "cx.text.invalid_boundary");
                CHECK(s.error().byte_offset() == off + cnt);
            } else {
                CHECK(s.has_value());
                CHECK(s->byte_size() == cnt);
                CHECK(s->utf8() == std::string_view(raw).substr(off, cnt));
                const OracleResult ora = oracle_validate_utf8(s->utf8());
                CHECK(ora.valid);
                CHECK(s->code_points() == ora.code_points);
            }
        }
    }

    // Explicit negative and arithmetic wrap-around / overflow bounds tests.
    const auto neg_off = tv.slice_bytes(-1, 0);
    CHECK(!neg_off && neg_off.error().kind() == cx::TextErrorCode::out_of_range &&
          neg_off.error().byte_offset() == 0);

    const auto min_off = tv.slice_bytes(std::numeric_limits<std::int64_t>::min(), 0);
    CHECK(!min_off && min_off.error().kind() == cx::TextErrorCode::out_of_range &&
          min_off.error().byte_offset() == 0);

    const auto neg_cnt = tv.slice_bytes(4, -1);
    CHECK(!neg_cnt && neg_cnt.error().kind() == cx::TextErrorCode::out_of_range &&
          neg_cnt.error().byte_offset() == 4);

    const auto min_cnt = tv.slice_bytes(2, std::numeric_limits<std::int64_t>::min());
    CHECK(!min_cnt && min_cnt.error().kind() == cx::TextErrorCode::out_of_range &&
          min_cnt.error().byte_offset() == 2);

    constexpr std::size_t smax = std::numeric_limits<std::size_t>::max();
    const auto wrap1 = tv.slice_bytes(std::size_t{2}, smax);
    CHECK(!wrap1 && wrap1.error().kind() == cx::TextErrorCode::out_of_range &&
          wrap1.error().byte_offset() == 11);

    const auto wrap2 = tv.slice_bytes(smax, std::size_t{1});
    CHECK(!wrap2 && wrap2.error().kind() == cx::TextErrorCode::out_of_range &&
          wrap2.error().byte_offset() == 11);

    const auto wrap3 = tv.slice_bytes(smax, smax);
    CHECK(!wrap3 && wrap3.error().kind() == cx::TextErrorCode::out_of_range &&
          wrap3.error().byte_offset() == 11);

    const auto wrap4 = tv.slice_bytes(std::size_t{1}, smax - std::size_t{0});
    CHECK(!wrap4 && wrap4.error().kind() == cx::TextErrorCode::out_of_range &&
          wrap4.error().byte_offset() == 11);

    // Bounded<T, Lo, Hi> arguments to slice_bytes.
    const auto boff_res = cx::Bounded<int, 0, 11>::make(4);
    const auto bcnt_res = cx::Bounded<std::size_t, 0, 11>::make(7);
    if (!boff_res || !bcnt_res) {
        fail("bounded make failed", __LINE__);
        return;
    }
    ++checks;
    const auto bslice = tv.slice_bytes(*boff_res, *bcnt_res);
    if (!bslice) {
        fail("bslice.has_value()", __LINE__);
        return;
    }
    ++checks;
    CHECK(bslice->byte_size() == 7);
    CHECK(bslice->code_points() == 2);
    CHECK(bslice->utf8() == "\xE4\xB8\xAD\xF0\x9F\x98\x80");

    // Chained slicing on sub-slice.
    const auto inner = bslice->slice_bytes(3, 4);
    if (!inner) {
        fail("inner.has_value()", __LINE__);
        return;
    }
    ++checks;
    CHECK(inner->byte_size() == 4);
    CHECK(inner->code_points() == 1);
    CHECK(inner->utf8() == "\xF0\x9F\x98\x80");

    // Lvalue std::string and const std::string borrowing works cleanly while live.
    std::string owned = "hello \xE4\xB8\x96\xE7\x95\x8C";
    const auto from_lvalue = cx::TextView::check(owned);
    const std::string &const_ref = owned;
    const auto from_const_ref = cx::TextView::check(const_ref);
    if (!from_lvalue || !from_const_ref) {
        fail("lvalue string check failed", __LINE__);
        return;
    }
    ++checks;
    CHECK(from_lvalue->code_points() == 8);
    CHECK(*from_const_ref == *from_lvalue);
}

} // namespace

int main() {
    std::uint64_t checks = 0;
    test_byte_views(checks);
    test_all_unicode_scalars_and_surrogates(checks);
    test_exhaustive_1_and_2_byte_and_bounded_3_4_byte(checks);
    test_scalar_width_transitions_and_multilingual(checks);
    test_embedded_nul_and_ordering(checks);
    test_malformed_truncated_and_precise_offsets(checks);
    test_slice_bounds_and_every_multibyte_split(checks);
    std::cout << "PASS core_text_test checks=" << checks << '\n';
    return 0;
}
