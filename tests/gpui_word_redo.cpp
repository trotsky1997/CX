// SPDX-License-Identifier: Apache-2.0
#include <cx/gpui/actions.hpp>
#include <cx/gpui/platform_events.hpp>
#include <cx/gpui/text_field.hpp>
#include <cx/gpui/text_editor.hpp>
#include <cassert>
#include <variant>
using namespace cx::gpui;
int main() {
    const auto ctrl = static_cast<std::uint8_t>(Modifier::control);
    const auto shift_ctrl = Modifier::shift | Modifier::control;
    assert(KeyStroke::parse("ctrl-y").key == Key::y);
    for (auto kind : {NativeKeySet::win32, NativeKeySet::x11}) {
        PlatformEventAdapter adapter(kind);
        WindowEvent event{}; event.kind = WindowEventKind::key_down;
        event.code = kind == NativeKeySet::win32 ? 'Y' : 'y';
        auto translated = adapter.translate(event);
        assert(translated && std::get<KeyEvent>(*translated).key == Key::y);
    }
    TextField field(1); field.set_focused(true);
    using Result = TextField::Result;
    auto key = [&](Key value, std::uint8_t modifiers = 0) {
        return field.handle(KeyEvent{value, true, modifiers});
    };
    assert(field.set_text("one,  two") == Result::changed);
    assert(field.set_selection(0,0) == Result::handled);
    assert(key(Key::right,ctrl) == Result::handled && field.caret() == 3);
    assert(key(Key::right,ctrl) == Result::handled && field.caret() == 6);
    assert(key(Key::right,ctrl) == Result::handled && field.caret() == 9);
    assert(key(Key::left,shift_ctrl) == Result::handled && field.anchor() == 9 && field.caret() == 6);
    assert(key(Key::backspace,ctrl) == Result::changed && field.text() == "one,  ");
    assert(key(Key::z,ctrl) == Result::changed && field.text() == "one,  two");
    assert(field.anchor() == 9 && field.caret() == 6);
    assert(key(Key::y,ctrl) == Result::changed && field.text() == "one,  ");
    assert(key(Key::z,ctrl) == Result::changed);
    assert(key(Key::z,shift_ctrl) == Result::changed);
    assert(field.set_text("a\xcc\x81 \xe4\xb8\xad\xe6\x96\x87!") == Result::changed);
    assert(field.set_selection(0,0) == Result::handled);
    assert(key(Key::right,ctrl) == Result::handled && field.caret() == 4);
    assert(key(Key::delete_key,ctrl) == Result::changed && field.text() == "a\xcc\x81 !");
    assert(key(Key::z,ctrl) == Result::changed && field.caret() == 4);
    assert(field.set_selection(0,0) == Result::handled);
    assert(key(Key::backspace,ctrl) == Result::handled);
    TextEditorState editor(2); editor.set_focused(true);
    assert(editor.set_text("one,  two") == TextEditorResult::changed);
    assert(editor.set_selection(0,0) == TextEditorResult::handled);
    assert(editor.handle(KeyEvent{Key::right,true,ctrl}) == TextEditorResult::handled && editor.caret()==3);
    assert(editor.handle(KeyEvent{Key::right,true,ctrl}) == TextEditorResult::handled && editor.caret()==6);
    assert(editor.handle(TextEvent{"!"}) == TextEditorResult::changed);
    assert(editor.handle(KeyEvent{Key::z,true,ctrl}) == TextEditorResult::changed);
    editor.set_read_only(true);
    assert(editor.handle(KeyEvent{Key::y,true,ctrl}) == TextEditorResult::read_only);
    editor.set_read_only(false);
    assert(editor.handle(KeyEvent{Key::y,true,ctrl}) == TextEditorResult::changed);
}
