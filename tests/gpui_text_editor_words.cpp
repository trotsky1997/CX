#include "../support/cx/gpui/text_editor.hpp"

#include <cx/test/unit.hpp>
#include <cstdint>

using namespace cx::gpui;

CX_TEST("gpui.text-editor", "word navigation and deletion") {
    TextEditorState editor(1);
    editor.set_focused(true);
    const auto ctrl = static_cast<std::uint8_t>(Modifier::control);
    const auto shift_ctrl = Modifier::shift | Modifier::control;
    auto key = [&](Key value, std::uint8_t modifiers = 0) {
        return editor.handle(KeyEvent{value, true, modifiers});
    };
    CX_REQUIRE(editor.set_text("one,  two\nthree") == TextEditorResult::changed);
    CX_REQUIRE(editor.set_selection(0, 0) == TextEditorResult::handled);
    CX_REQUIRE(key(Key::right, ctrl) == TextEditorResult::handled && editor.caret() == 3);
    CX_REQUIRE(key(Key::right, ctrl) == TextEditorResult::handled && editor.caret() == 6);
    CX_REQUIRE(key(Key::right, ctrl) == TextEditorResult::handled && editor.caret() == 10);
    CX_REQUIRE(key(Key::left, ctrl) == TextEditorResult::handled && editor.caret() == 6);
    CX_REQUIRE(key(Key::left, shift_ctrl) == TextEditorResult::handled);
    CX_REQUIRE(editor.anchor() == 6 && editor.caret() == 3);
    CX_REQUIRE(key(Key::left, ctrl) == TextEditorResult::handled && editor.caret() == 3);
    CX_REQUIRE(key(Key::backspace, ctrl) == TextEditorResult::changed && editor.text() == ",  two\nthree");
    CX_REQUIRE(editor.undo() == TextEditorResult::changed && editor.text() == "one,  two\nthree");

    // Combining marks stay with their base and a non-ASCII run stays intact.
    CX_REQUIRE(editor.set_text("a\xcc\x81 \xe4\xb8\xad\xe6\x96\x87!") == TextEditorResult::changed);
    CX_REQUIRE(editor.set_selection(0, 0) == TextEditorResult::handled);
    CX_REQUIRE(key(Key::right, ctrl) == TextEditorResult::handled && editor.caret() == 4);
    CX_REQUIRE(key(Key::right, ctrl) == TextEditorResult::handled && editor.caret() == 10);
    CX_REQUIRE(key(Key::left, ctrl) == TextEditorResult::handled && editor.caret() == 4);
    CX_REQUIRE(key(Key::delete_key, ctrl) == TextEditorResult::changed && editor.text() == "a\xcc\x81 !");
    CX_REQUIRE(editor.undo() == TextEditorResult::changed && editor.text() == "a\xcc\x81 \xe4\xb8\xad\xe6\x96\x87!");
    CX_REQUIRE(editor.set_selection(0, 3) == TextEditorResult::handled);
    CX_REQUIRE(key(Key::delete_key, ctrl) == TextEditorResult::changed && editor.text() == " \xe4\xb8\xad\xe6\x96\x87!");
    CX_REQUIRE(editor.undo() == TextEditorResult::changed && editor.selection().begin == 0 && editor.selection().end == 3);
    editor.set_read_only(true);
    CX_REQUIRE(key(Key::backspace, ctrl) == TextEditorResult::read_only);
}

int main() { return cx::test::run().exit_code(); }
