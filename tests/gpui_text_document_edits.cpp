#if __has_include("cx/gpui/text_document_edits.hpp")
#include "cx/gpui/text_document_edits.hpp"
#elif __has_include("support/cx/gpui/text_document_edits.hpp")
#include "support/cx/gpui/text_document_edits.hpp"
#else
#include "../support/cx/gpui/text_document_edits.hpp"
#endif

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace cx::gpui;

int g_failures = 0;

void expect_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "Check failed at line " << line << ": " << expr << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) expect_true(static_cast<bool>(expr), #expr, __LINE__)

void test_formatter_multi_range_and_single_undo_on_text_buffer() {
    TextBuffer buffer;
    CHECK(buffer.set_text("fn  main( a:i32,b:i32 ){return a+b;}") == TextBuffer::Status::ok);
    // Select "return" at [24, 30)
    CHECK(buffer.set_selection(24, 30) == TextBuffer::Status::ok);

    std::uint64_t version = 1;
    // Deliberately pass edits out of source order (like some formatters/LSP servers).
    const std::vector<SourceEdit> edits{
        {32, 33, " + "},  // "+" -> " + "
        {23, 24, "{ "},   // "{" -> "{ "
        {35, 36, " }"},   // "}" -> " }"
        {2, 4, " "},      // "  " -> " "
        {9, 10, ""},      // "( " -> "("
        {11, 12, ": "},   // ":" -> ": "
        {15, 16, ", "},   // "," -> ", "
        {17, 18, ": "},   // ":" -> ": "
        {21, 22, ""}      // " )" -> ")"
    };

    const auto res = apply_text_edits(buffer, version, 1, edits);
    CHECK(res.has_value());
    if (!res) return;

    CHECK(res->changed);
    CHECK(res->previous_version == 1);
    CHECK(res->new_version == 2);
    CHECK(version == 2);
    CHECK(res->applied_edits == 9);
    CHECK(buffer.text() == "fn main(a: i32, b: i32){ return a + b; }");

    // "return" remained selected despite edits both before and after it.
    const auto sel = buffer.selection();
    CHECK(buffer.text().substr(sel.begin, sel.size()) == "return");

    // Entire multi-range transaction undoes and redoes in ONE step on TextBuffer.
    CHECK(buffer.can_undo());
    CHECK(buffer.undo());
    CHECK(buffer.text() == "fn  main( a:i32,b:i32 ){return a+b;}");
    CHECK(!buffer.can_undo());
    CHECK(buffer.can_redo());
    CHECK(buffer.redo());
    CHECK(buffer.text() == "fn main(a: i32, b: i32){ return a + b; }");
}

void test_unicode_multibyte_selection_and_cursor_mapping() {
    // Bytes: "caf\xc3\xa9 " (6) + "\xe4\xb8\xad\xe6\x96\x87 " (7) + "\xf0\x9f\x9a\x80!" (5) = 18 bytes
    const std::string initial = "caf\xc3\xa9 \xe4\xb8\xad\xe6\x96\x87 \xf0\x9f\x9a\x80!";
    TextDocument doc;
    CHECK(doc.set_text(initial) == TextBuffer::Status::ok);
    const auto v1 = doc.version();

    // Backward selection over "\xe4\xb8\xad\xe6\x96\x87" [6, 12): anchor = 12, caret = 6.
    CHECK(doc.set_selection(12, 6) == TextBuffer::Status::ok);

    // Replace "caf\xc3\xa9" [0, 5) -> "tea" (3 bytes), replace "!" [17, 18) -> "\xf0\x9f\x8c\x9f" (4 bytes).
    const std::vector<SourceEdit> edits{
        {0, 5, "tea"},
        {17, 18, "\xf0\x9f\x8c\x9f"}
    };

    const auto res = doc.apply_edits(v1, edits);
    CHECK(res.has_value());
    if (!res) return;

    CHECK(doc.text() == "tea \xe4\xb8\xad\xe6\x96\x87 \xf0\x9f\x9a\x80\xf0\x9f\x8c\x9f");
    // Backward selection preserved on "\xe4\xb8\xad\xe6\x96\x87" shifted by (3 - 5) = -2 => anchor=10, caret=4.
    CHECK(doc.anchor() == 10);
    CHECK(doc.caret() == 4);
    CHECK(doc.text().substr(4, 6) == "\xe4\xb8\xad\xe6\x96\x87");

    // TextDocument::undo restores both original text AND exact backward selection (12, 6) in one step.
    CHECK(doc.undo());
    CHECK(doc.text() == initial);
    CHECK(doc.anchor() == 12);
    CHECK(doc.caret() == 6);
    CHECK(doc.version() > res->new_version);

    // Stale pre-undo version is rejected even after undo!
    const auto stale_after_undo = doc.apply_edits(v1, edits);
    CHECK(!stale_after_undo.has_value());
    CHECK(stale_after_undo.error().status == DocumentEditStatus::stale_version);

    // TextDocument::redo restores edited text AND mapped backward selection (10, 4).
    CHECK(doc.redo());
    CHECK(doc.text() == "tea \xe4\xb8\xad\xe6\x96\x87 \xf0\x9f\x9a\x80\xf0\x9f\x8c\x9f");
    CHECK(doc.anchor() == 10);
    CHECK(doc.caret() == 4);
}

void test_insertion_gravity_and_interior_utf8_clamping() {
    // 1. Collapsed caret at pure insertion with right vs left gravity.
    {
        TextBuffer buf;
        CHECK(buf.set_text("ab") == TextBuffer::Status::ok);
        CHECK(buf.set_selection(1, 1) == TextBuffer::Status::ok);
        std::uint64_t v = 0;
        const std::vector<SourceEdit> edits{{1, 1, "\xe2\x80\xa2"}, {1, 1, " "}};
        const auto r = apply_text_edits(buf, v, 0, edits, {CursorGravity::right, false});
        CHECK(r.has_value());
        CHECK(buf.text() == "a\xe2\x80\xa2 b");
        CHECK(buf.anchor() == 5);
        CHECK(buf.caret() == 5);
    }
    {
        TextBuffer buf;
        CHECK(buf.set_text("ab") == TextBuffer::Status::ok);
        CHECK(buf.set_selection(1, 1) == TextBuffer::Status::ok);
        std::uint64_t v = 0;
        const std::vector<SourceEdit> edits{{1, 1, "  "}};
        const auto r = apply_text_edits(buf, v, 0, edits, {CursorGravity::left, false});
        CHECK(r.has_value());
        CHECK(buf.text() == "a  b");
        CHECK(buf.anchor() == 1);
        CHECK(buf.caret() == 1);
    }

    // 2. Non-empty selection excludes pure insertions at its boundaries.
    {
        TextBuffer buf;
        CHECK(buf.set_text("word") == TextBuffer::Status::ok);
        CHECK(buf.set_selection(0, 4) == TextBuffer::Status::ok);
        std::uint64_t v = 0;
        const std::vector<SourceEdit> edits{{0, 0, "["}, {4, 4, "]"}};
        const auto r = apply_text_edits(buf, v, 0, edits);
        CHECK(r.has_value());
        CHECK(buf.text() == "[word]");
        CHECK(buf.anchor() == 1);
        CHECK(buf.caret() == 5);
        CHECK(buf.text().substr(1, 4) == "word");
    }

    // 3. Caret strictly inside a replaced range snaps to a valid UTF-8 boundary inside replacement.
    {
        TextBuffer buf;
        CHECK(buf.set_text("0123456") == TextBuffer::Status::ok);
        CHECK(buf.set_selection(3, 3) == TextBuffer::Status::ok); // inside [1, 6)
        std::uint64_t v = 0;
        // Replace "12345" [1, 6) with 4-byte rocket "\xf0\x9f\x9a\x80" (bytes 0..4).
        // Relative offset 2 falls in the middle of the 4-byte code point and must snap to 0 -> byte 1.
        const std::vector<SourceEdit> edits{{1, 6, "\xf0\x9f\x9a\x80"}};
        const auto r = apply_text_edits(buf, v, 0, edits);
        CHECK(r.has_value());
        CHECK(buf.text() == "0\xf0\x9f\x9a\x80" "6");
        CHECK(buf.anchor() == 1);
        CHECK(buf.caret() == 1);
    }

    // 4. Grapheme alignment option keeps caret outside combining mark cluster.
    {
        TextBuffer buf;
        CHECK(buf.set_text("eb") == TextBuffer::Status::ok);
        CHECK(buf.set_selection(0, 1) == TextBuffer::Status::ok); // "e" selected
        std::uint64_t v = 0;
        // Insert combining acute accent "\xcc\x81" right after 'e'.
        const std::vector<SourceEdit> edits{{1, 1, "\xcc\x81"}};
        const auto r = apply_text_edits(buf, v, 0, edits, {CursorGravity::right, true});
        CHECK(r.has_value());
        CHECK(buf.text() == "e\xcc\x81" "b");
        // Selection expanded to cover the whole grapheme cluster [0, 3).
        CHECK(buf.anchor() == 0);
        CHECK(buf.caret() == 3);
    }
}

void test_line_position_edits_unicode() {
    TextBuffer buf;
    // Line 0: "let \xc3\xa9 = 1;" (10 bytes)
    // Line 1: "let \xe4\xb8\xad = 2;" (11 bytes)
    CHECK(buf.set_text("let \xc3\xa9 = 1;\nlet \xe4\xb8\xad = 2;") == TextBuffer::Status::ok);
    CHECK(buf.set_selection(11, 18) == TextBuffer::Status::ok); // "let \xe4\xb8\xad" on line 1
    std::uint64_t version = 3;

    const std::vector<LineSourceEdit> line_edits{
        {{{0, 9}, {0, 10}}, ";\n// ok"},
        {{{1, 4}, {1, 7}}, "\xf0\x9f\x9a\x80"} // replace "\xe4\xb8\xad" [15, 18) with rocket (4 bytes)
    };
    const auto res = apply_line_edits(buf, version, 3, line_edits);
    CHECK(res.has_value());
    CHECK(version == 4);
    CHECK(buf.text() == "let \xc3\xa9 = 1;\n// ok\nlet \xf0\x9f\x9a\x80 = 2;");

    // Column inside multi-byte UTF-8 character is rejected atomically.
    const std::vector<LineSourceEdit> bad_col{
        {{{0, 5}, {0, 6}}, "x"} // byte 5 is continuation byte of "\xc3\xa9"
    };
    const auto bad_res = apply_line_edits(buf, version, 4, bad_col);
    CHECK(!bad_res.has_value());
    CHECK(bad_res.error().status == DocumentEditStatus::invalid_boundary);
    CHECK(version == 4);
}

void test_atomic_error_rejections_and_noop() {
    TextBuffer buf(32); // small max_bytes
    const std::string initial = "a\xc3\xa9" "b\xe4\xb8\xad" "c"; // 1 + 2 + 1 + 3 + 1 = 8 bytes
    CHECK(buf.set_text(initial) == TextBuffer::Status::ok);
    CHECK(buf.set_selection(1, 4) == TextBuffer::Status::ok);
    std::uint64_t version = 10;

    auto verify_untouched = [&]() {
        CHECK(buf.text() == initial);
        CHECK(buf.anchor() == 1);
        CHECK(buf.caret() == 4);
        CHECK(version == 10);
        CHECK(!buf.can_undo());
    };

    // 1. Stale version (even with empty edits).
    {
        const auto r = apply_text_edits(buf, version, 9, {});
        CHECK(!r.has_value());
        CHECK(r.error().status == DocumentEditStatus::stale_version);
        CHECK(r.error().expected_version == 9);
        CHECK(r.error().actual_version == 10);
        verify_untouched();
    }

    // 2. Overlapping edits.
    {
        const std::vector<SourceEdit> edits{{0, 4, "x"}, {3, 7, "y"}};
        const auto r = apply_text_edits(buf, version, 10, edits);
        CHECK(!r.has_value());
        CHECK(r.error().status == DocumentEditStatus::overlapping_edits);
        CHECK(r.error().edit_index == 1);
        verify_untouched();
    }

    // 3. UTF-8 boundary violation.
    {
        // Byte 2 is the continuation byte of "\xc3\xa9" at [1, 3).
        const std::vector<SourceEdit> edits{{0, 1, "X"}, {2, 3, "Y"}};
        const auto r = apply_text_edits(buf, version, 10, edits);
        CHECK(!r.has_value());
        CHECK(r.error().status == DocumentEditStatus::invalid_boundary);
        CHECK(r.error().edit_index == 1);
        verify_untouched();
    }

    // 4. Invalid UTF-8 in second edit does not apply first edit.
    {
        const std::vector<SourceEdit> edits{{0, 1, "X"}, {7, 8, "\xed\xa0\x80"}}; // UTF-16 surrogate
        const auto r = apply_text_edits(buf, version, 10, edits);
        CHECK(!r.has_value());
        CHECK(r.error().status == DocumentEditStatus::invalid_utf8);
        CHECK(r.error().edit_index == 1);
        verify_untouched();
    }

    // 5. Lone CR or CRLF under preserve_lf is rejected; CRLF succeeds under normalize_crlf.
    {
        const std::vector<SourceEdit> crlf_edits{{0, 1, "X\r\n"}};
        const auto r_fail = apply_text_edits(buf, version, 10, crlf_edits);
        CHECK(!r_fail.has_value());
        CHECK(r_fail.error().status == DocumentEditStatus::invalid_utf8);
        verify_untouched();
    }

    // 6. max_bytes overflow in later edit leaves earlier edit unapplied.
    {
        const std::vector<SourceEdit> edits{
            {0, 1, "12345"},
            {7, 8, "01234567890123456789012345"}
        };
        const auto r = apply_text_edits(buf, version, 10, edits);
        CHECK(!r.has_value());
        CHECK(r.error().status == DocumentEditStatus::too_large);
        CHECK(r.error().edit_index == 1);
        verify_untouched();
    }

    // 7. Identity/no-op edits do not push undo or bump version.
    {
        const std::vector<SourceEdit> noop_edits{{1, 3, "\xc3\xa9"}};
        const auto r = apply_text_edits(buf, version, 10, noop_edits);
        CHECK(r.has_value());
        CHECK(!r->changed);
        CHECK(r->new_version == 10);
        verify_untouched();
    }

    // 8. normalize_crlf option converts CRLF pairs to LF.
    {
        const std::vector<SourceEdit> crlf_edits{{0, 1, "A\r\n"}};
        const auto r = apply_text_edits(
            buf, version, 10, crlf_edits, {CursorGravity::right, false, TextBuffer::NewlineMode::normalize_crlf});
        CHECK(r.has_value());
        CHECK(r->changed);
        CHECK(version == 11);
        CHECK(buf.text() == "A\n\xc3\xa9" "b\xe4\xb8\xad" "c");
    }
}

void test_text_editor_state_and_read_only() {
    TextEditorState editor(ViewId{1});
    CHECK(editor.set_text("hello world\n") == TextEditorResult::changed);
    CHECK(editor.set_selection(6, 11) == TextEditorResult::handled ||
          editor.last_error().empty());

    const auto gen = editor.generation();
    const std::vector<SourceEdit> edits{
        {0, 5, "hi"},
        {11, 12, "!\n"}
    };
    const auto res = apply_text_edits(editor, gen, edits);
    CHECK(res.has_value());
    if (res) {
        CHECK(res->changed);
        CHECK(editor.text() == "hi world!\n");
        CHECK(editor.anchor() == 3);
        CHECK(editor.caret() == 8);
        CHECK(editor.generation() > gen);
    }

    // Stale generation on TextEditorState is rejected atomically.
    const auto stale = apply_text_edits(editor, gen, {{0, 2, "yo"}});
    CHECK(!stale.has_value());
    CHECK(stale.error().status == DocumentEditStatus::stale_version);
    CHECK(editor.text() == "hi world!\n");

    // Read-only TextDocument rejects edits.
    TextDocument doc;
    CHECK(doc.set_text("abc") == TextBuffer::Status::ok);
    const auto v = doc.version();
    doc.set_read_only(true);
    const auto ro = doc.apply_edits(v, {{0, 1, "A"}});
    CHECK(!ro.has_value());
    CHECK(ro.error().status == DocumentEditStatus::read_only);
    CHECK(doc.text() == "abc");
}

} // namespace

int main() {
    test_formatter_multi_range_and_single_undo_on_text_buffer();
    test_unicode_multibyte_selection_and_cursor_mapping();
    test_insertion_gravity_and_interior_utf8_clamping();
    test_line_position_edits_unicode();
    test_atomic_error_rejections_and_noop();
    test_text_editor_state_and_read_only();

    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed.\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
