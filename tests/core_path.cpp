// SPDX-License-Identifier: Apache-2.0
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <cx/core/path.hpp>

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
// Static ABI, Ownership, Borrowing, and Constructor Invariants
// ============================================================================

// Existing Error / TextError ABI preserved unchanged.
static_assert(sizeof(cx::Error) == 2);
static_assert(std::is_trivially_copyable_v<cx::TextError>);
static_assert(std::is_trivially_copyable_v<cx::PathError>);
static_assert(std::is_standard_layout_v<cx::PathError>);
static_assert(!std::is_default_constructible_v<cx::PathError>);
static_assert(!std::is_constructible_v<cx::PathError, const char *>);
static_assert(!std::is_constructible_v<cx::PathError, std::string_view>);
static_assert(std::same_as<cx::Result<cx::Path, cx::PathError>,
                           std::expected<cx::Path, cx::PathError>>);
static_assert(std::same_as<cx::Result<cx::Text, cx::PathError>,
                           std::expected<cx::Text, cx::PathError>>);

// No unchecked public constructors or implicit conversions.
static_assert(std::is_default_constructible_v<cx::Path>);
static_assert(std::is_nothrow_default_constructible_v<cx::Path>);
static_assert(std::is_copy_constructible_v<cx::Path>);
static_assert(std::is_copy_assignable_v<cx::Path>);
static_assert(std::is_nothrow_move_constructible_v<cx::Path>);
static_assert(std::is_nothrow_move_assignable_v<cx::Path>);
static_assert(!std::is_constructible_v<cx::Path, std::filesystem::path>);
static_assert(!std::is_constructible_v<cx::Path, std::string>);
static_assert(!std::is_constructible_v<cx::Path, std::string_view>);
static_assert(!std::is_constructible_v<cx::Path, const char *>);
static_assert(!std::is_constructible_v<cx::Path, std::nullptr_t>);
static_assert(!std::is_convertible_v<cx::Path, std::filesystem::path>);

// Lvalue-only native() borrow; rvalues (including const rvalues) deleted.
template <class T>
concept can_call_native = requires(T &&p) { std::forward<T>(p).native(); };
template <class T>
concept can_call_from_utf8 = requires(T &&v) { cx::Path::from_utf8(std::forward<T>(v)); };

static_assert(can_call_native<cx::Path &>);
static_assert(can_call_native<const cx::Path &>);
static_assert(!can_call_native<cx::Path>);
static_assert(!can_call_native<cx::Path &&>);
static_assert(!can_call_native<const cx::Path>);
static_assert(!can_call_native<const cx::Path &&>);
static_assert(can_call_from_utf8<std::string_view>);
static_assert(!can_call_from_utf8<std::nullptr_t>);

// noexcept contracts.
static_assert(noexcept(std::declval<const cx::Path &>().native()));
static_assert(noexcept(std::declval<const cx::Path &>().empty()));
static_assert(noexcept(std::declval<const cx::Path &>().is_absolute()));
static_assert(!noexcept(cx::Path::from_utf8(std::string_view{})));
static_assert(!noexcept(std::declval<const cx::Path &>().to_text()));

void test_empty_multilingual_and_roundtrip(std::uint64_t &checks) {
    // Default empty Path.
    const cx::Path empty_p{};
    CHECK(empty_p.empty());
    CHECK(!empty_p.is_absolute());
    CHECK(empty_p.native().empty());
    CHECK(empty_p.parent().empty());
    CHECK(empty_p.filename().empty());
    const auto empty_txt = empty_p.to_text();
    if (!empty_txt) {
        fail("empty_p.to_text() failed", __LINE__);
        return;
    }
    CHECK(empty_txt->empty());

    // Multilingual UTF-8 path (ASCII + 2-byte + 3-byte + 4-byte supplementary scalar U+1F680).
    const std::string multi = "docs/Caf\xC3\xA9/\xE4\xB8\xAD\xE6\x96\x87-\xF0\x9F\x9A\x80.txt";
    const auto p_res = cx::Path::from_utf8(multi);
    if (!p_res) {
        fail("from_utf8 multilingual failed", __LINE__);
        return;
    }
    const cx::Path &p = *p_res;
    CHECK(!p.empty());
    CHECK(!p.is_absolute());

    // Lossless UTF-8 round-trip through native encoding.
    const auto rt = p.to_text();
    if (!rt) {
        fail("to_text multilingual round-trip failed", __LINE__);
        return;
    }
    CHECK(rt->utf8() == multi);
    CHECK(rt->code_points() == 18);

    // Lexical parent() and filename().
    const cx::Path fname = p.filename();
    const auto fname_txt = fname.to_text();
    if (!fname_txt) {
        fail("filename.to_text() failed", __LINE__);
        return;
    }
    CHECK(fname_txt->utf8() == "\xE4\xB8\xAD\xE6\x96\x87-\xF0\x9F\x9A\x80.txt");

    const cx::Path par = p.parent();
    const auto par_txt = par.to_text();
    if (!par_txt) {
        fail("parent.to_text() failed", __LINE__);
        return;
    }
    CHECK(par_txt->utf8() == "docs/Caf\xC3\xA9");

    // Single-component path has empty lexical parent.
    const auto single = cx::Path::from_utf8("readme.md");
    if (!single) {
        fail("single from_utf8 failed", __LINE__);
        return;
    }
    CHECK(single->parent().empty());
    const auto single_fn = single->filename().to_text();
    if (!single_fn) {
        fail("single filename to_text failed", __LINE__);
        return;
    }
    CHECK(single_fn->utf8() == "readme.md");
}

void test_nul_and_utf8_rejections(std::uint64_t &checks) {
    // Embedded NUL in from_utf8.
    const auto nul_u8 = cx::Path::from_utf8(std::string_view("dir\0file", 8));
    if (nul_u8) {
        fail("expected embedded_nul in from_utf8", __LINE__);
        return;
    }
    CHECK(nul_u8.error().kind() == cx::PathErrorCode::embedded_nul);
    CHECK(nul_u8.error().code() == "cx.path.embedded_nul");
    CHECK(nul_u8.error().domain() == "cx.path");
    CHECK(nul_u8.error().operation_id() == cx::PathOperation::path_from_utf8);
    CHECK(nul_u8.error().operation() == "Path::from_utf8");
    CHECK(nul_u8.error().has_offset());
    CHECK(nul_u8.error().offset() == 3);

    // Invalid UTF-8 in from_utf8 (surrogate and >U+10FFFF).
    const auto bad_sur = cx::Path::from_utf8("ok\xED\xA0\x80");
    if (bad_sur) {
        fail("expected invalid_utf8 for surrogate", __LINE__);
        return;
    }
    CHECK(bad_sur.error().kind() == cx::PathErrorCode::invalid_utf8);
    CHECK(bad_sur.error().code() == "cx.path.invalid_utf8");
    CHECK(bad_sur.error().has_offset());
    CHECK(bad_sur.error().offset() == 2);

    const auto bad_hi = cx::Path::from_utf8("abc\xF4\x90\x80\x80");
    if (bad_hi) {
        fail("expected invalid_utf8 for >U+10FFFF", __LINE__);
        return;
    }
    CHECK(bad_hi.error().kind() == cx::PathErrorCode::invalid_utf8);
    CHECK(bad_hi.error().offset() == 3);

    // Embedded native NUL in Path::native.
#ifdef _WIN32
    const std::wstring native_nul(L"a\0b", 3);
#else
    const std::string native_nul("a\0b", 3);
#endif
    const auto nul_nat = cx::Path::native(std::filesystem::path(native_nul));
    if (nul_nat) {
        fail("expected embedded_nul in Path::native", __LINE__);
        return;
    }
    CHECK(nul_nat.error().kind() == cx::PathErrorCode::embedded_nul);
    CHECK(nul_nat.error().operation_id() == cx::PathOperation::path_native);
    CHECK(nul_nat.error().has_offset());
    CHECK(nul_nat.error().offset() == 1);
}

void test_joins_and_platform_encoding(std::uint64_t &checks) {
    const auto base_res = cx::Path::from_utf8("workspace");
    const auto rel_res = cx::Path::from_utf8("sub/file.txt");
    const auto dotdot_res = cx::Path::from_utf8("../outside");
    if (!base_res || !rel_res || !dotdot_res) {
        fail("relative path setup failed", __LINE__);
        return;
    }

    // Valid relative join.
    const auto joined = base_res->join(*rel_res);
    if (!joined) {
        fail("valid relative join failed", __LINE__);
        return;
    }
    const auto joined_fn = joined->filename().to_text();
    if (!joined_fn) {
        fail("joined filename to_text failed", __LINE__);
        return;
    }
    CHECK(joined_fn->utf8() == "file.txt");

    // Lexical join does NOT normalize ".." or promise containment.
    const auto unnorm = base_res->join(*dotdot_res);
    if (!unnorm) {
        fail("lexical .. join should succeed without normalizing", __LINE__);
        return;
    }
    const auto unnorm_txt = unnorm->to_text();
    if (!unnorm_txt) {
        fail("unnorm to_text failed", __LINE__);
        return;
    }
    CHECK(unnorm_txt->utf8().find("..") != std::string_view::npos);

    // Root-directory join rejected on all platforms ("/abs").
    const auto slash_abs = cx::Path::from_utf8("/abs");
    if (!slash_abs) {
        fail("/abs from_utf8 failed", __LINE__);
        return;
    }
    const auto bad_join_slash = base_res->join(*slash_abs);
    if (bad_join_slash) {
        fail("expected non_relative_join for /abs", __LINE__);
        return;
    }
    CHECK(bad_join_slash.error().kind() == cx::PathErrorCode::non_relative_join);
    CHECK(bad_join_slash.error().code() == "cx.path.non_relative_join");
    CHECK(bad_join_slash.error().operation_id() == cx::PathOperation::path_join);
    CHECK(!bad_join_slash.error().has_offset());

#ifdef _WIN32
    // Windows: drive-relative (C:foo), bare drive (C:), root-relative (\foo),
    // absolute (C:\foo), and UNC (\\server\share) must ALL be rejected by join().
    const char *win_non_rel[] = {"C:foo", "c:bar", "C:", "\\foo", "C:\\foo", "\\\\server\\share"};
    for (std::size_t i = 0; i < 6; ++i) {
        const auto rhs = cx::Path::from_utf8(win_non_rel[i]);
        if (!rhs) {
            fail("windows rhs from_utf8 failed", __LINE__);
            return;
        }
        const auto rej = base_res->join(*rhs);
        if (rej) {
            fail("expected non_relative_join on Windows root/drive-relative path", __LINE__);
            return;
        }
        CHECK(rej.error().kind() == cx::PathErrorCode::non_relative_join);
    }

    const auto win_abs = cx::Path::from_utf8("C:\\dir\\file.txt");
    const auto win_drive_rel = cx::Path::from_utf8("C:foo");
    if (!win_abs || !win_drive_rel) {
        fail("win abs/drive_rel from_utf8 failed", __LINE__);
        return;
    }
    CHECK(win_abs->is_absolute());
    CHECK(!win_drive_rel->is_absolute());

    // Windows: preserve ill-formed native UTF-16 surrogates in Path::native,
    // and strictly reject them in to_text() with exact code-unit offset (no U+FFFD).
    {
        std::wstring lone_high = L"ok";
        lone_high.push_back(static_cast<wchar_t>(0xD800u));
        const auto p_hi = cx::Path::native(std::filesystem::path(lone_high));
        if (!p_hi) {
            fail("Path::native should preserve Windows UTF-16", __LINE__);
            return;
        }
        CHECK(p_hi->native().native() == lone_high);
        const auto t_hi = p_hi->to_text();
        if (t_hi) {
            fail("to_text must reject lone high surrogate", __LINE__);
            return;
        }
        CHECK(t_hi.error().kind() == cx::PathErrorCode::invalid_encoding);
        CHECK(t_hi.error().code() == "cx.path.invalid_encoding");
        CHECK(t_hi.error().operation_id() == cx::PathOperation::path_to_text);
        CHECK(t_hi.error().has_offset());
        CHECK(t_hi.error().offset() == 2);
    }
    {
        std::wstring lone_low = L"a";
        lone_low.push_back(static_cast<wchar_t>(0xDC00u));
        lone_low.push_back(L'z');
        const auto p_lo = cx::Path::native(std::filesystem::path(lone_low));
        if (!p_lo) {
            fail("Path::native should preserve lone low surrogate", __LINE__);
            return;
        }
        const auto t_lo = p_lo->to_text();
        if (t_lo) {
            fail("to_text must reject lone low surrogate", __LINE__);
            return;
        }
        CHECK(t_lo.error().kind() == cx::PathErrorCode::invalid_encoding);
        CHECK(t_lo.error().offset() == 1);
    }
    {
        std::wstring bad_pair = L"xy";
        bad_pair.push_back(static_cast<wchar_t>(0xD83Du));
        bad_pair.push_back(L'A'); // not a low surrogate
        const auto p_bp = cx::Path::native(std::filesystem::path(bad_pair));
        if (!p_bp) {
            fail("Path::native should preserve unpaired high surrogate", __LINE__);
            return;
        }
        const auto t_bp = p_bp->to_text();
        if (t_bp) {
            fail("to_text must reject high surrogate followed by non-low", __LINE__);
            return;
        }
        CHECK(t_bp.error().kind() == cx::PathErrorCode::invalid_encoding);
        CHECK(t_bp.error().offset() == 2);
    }
#else
    // POSIX: preserve non-UTF-8 native byte names in Path::native, reject in to_text().
    CHECK(slash_abs->is_absolute());
    {
        const std::string raw_bytes("dir/\xFF\xFE.bin", 10);
        const auto p_raw = cx::Path::native(std::filesystem::path(raw_bytes));
        if (!p_raw) {
            fail("Path::native must preserve non-UTF-8 POSIX bytes", __LINE__);
            return;
        }
        CHECK(p_raw->native().native() == raw_bytes);
        const auto t_raw = p_raw->to_text();
        if (t_raw) {
            fail("to_text must reject non-UTF-8 POSIX bytes", __LINE__);
            return;
        }
        CHECK(t_raw.error().kind() == cx::PathErrorCode::invalid_utf8);
        CHECK(t_raw.error().code() == "cx.path.invalid_utf8");
        CHECK(t_raw.error().has_offset());
        CHECK(t_raw.error().offset() == 4);
    }
    // POSIX: backslash is an ordinary filename byte, not a separator or root.
    {
        const auto bs = cx::Path::from_utf8("foo\\bar");
        if (!bs) {
            fail("POSIX backslash filename failed", __LINE__);
            return;
        }
        const auto j_bs = base_res->join(*bs);
        if (!j_bs) {
            fail("POSIX join with backslash filename failed", __LINE__);
            return;
        }
        const auto fn_bs = j_bs->filename().to_text();
        if (!fn_bs) {
            fail("POSIX backslash filename to_text failed", __LINE__);
            return;
        }
        CHECK(fn_bs->utf8() == "foo\\bar");
    }
#endif
}

void test_ownership_copy_and_move(std::uint64_t &checks) {
    auto orig_res = cx::Path::from_utf8("alpha/beta");
    if (!orig_res) {
        fail("orig path failed", __LINE__);
        return;
    }
    cx::Path orig = std::move(*orig_res);

    cx::Path copy(orig);
    CHECK(copy == orig);

    cx::Path moved_dst(std::move(copy));
    CHECK(moved_dst == orig);
#ifndef CX_PATH_STRICT_TEST
    // In ordinary C++23, moved-from Path is explicitly guaranteed empty.
    CHECK(copy.empty());
    CHECK(copy.native().empty());
#endif

    // Reinitializing moved-from Path restores ownership cleanly in both ordinary and Strict.
    copy = moved_dst;
    CHECK(copy == orig);

#ifndef CX_PATH_STRICT_TEST
    // Self-move keeps Path intact.
    cx::Path &self_ref = moved_dst;
    moved_dst = std::move(self_ref);
    CHECK(moved_dst == orig);
#endif
}

} // namespace

int main() {
    std::uint64_t checks = 0;
    test_empty_multilingual_and_roundtrip(checks);
    test_nul_and_utf8_rejections(checks);
    test_joins_and_platform_encoding(checks);
    test_ownership_copy_and_move(checks);
    std::cout << "PASS core_path checks=" << checks << '\n';
    return 0;
}
