#include "cx/gpui/text_field.hpp"

#include <cassert>
#include <string>
#include <variant>

using namespace cx::gpui;

namespace {
using Result = TextField::Result;

Result key(TextField& field, Key value, std::uint8_t modifiers = 0) {
    return field.handle(KeyEvent{value, true, modifiers, false});
}

void unicode_editing() {
    TextField field(1);
    assert(field.set_text("A\xC3\xA9\xF0\x9F\x98\x80Z") == Result::changed);
    assert(field.caret() == 8);
    assert(key(field, Key::left) == Result::unhandled);
    field.set_focused(true);
    assert(key(field, Key::left) == Result::handled);
    assert(field.caret() == 7);
    assert(key(field, Key::left, static_cast<std::uint8_t>(Modifier::shift)) == Result::handled);
    assert(field.selection().begin == 3 && field.selection().end == 7);
    assert(field.handle(TextEvent{"x"}) == Result::changed);
    assert(field.text() == "A\xC3\xA9xZ");
    assert(key(field, Key::backspace) == Result::changed);
    assert(field.text() == "A\xC3\xA9Z");
    assert(key(field, Key::left) == Result::handled);
    assert(key(field, Key::delete_key) == Result::changed);
    assert(field.text() == "A\xC3\xA9");
    assert(key(field, Key::backspace) == Result::changed);
    assert(field.text() == "A");
}

void selection_and_errors() {
    TextField field(2, {}, 4);
    field.set_focused(true);
    assert(field.set_text("a\xC3\xA9") == Result::changed);
    assert(field.set_selection(2, 3) == Result::invalid_utf8);
    assert(field.caret() == 3);
    assert(field.set_text("a\nb") == Result::line_break);
    assert(field.set_text("\xFF") == Result::invalid_utf8);
    assert(field.handle(TextEvent{"xx"}) == Result::too_large);
    assert(field.text() == "a\xC3\xA9");
    assert(key(field, Key::a, static_cast<std::uint8_t>(Modifier::control)) == Result::handled);
    assert(field.selection().size() == 3);
    assert(key(field, Key::home) == Result::handled);
    assert(field.caret() == 0 && field.selection().empty());
    assert(key(field, Key::end, static_cast<std::uint8_t>(Modifier::shift)) == Result::handled);
    assert(field.selection().size() == 3);
    assert(key(field, Key::backspace) == Result::changed);
    assert(field.text().empty());
    assert(key(field, Key::z, static_cast<std::uint8_t>(Modifier::control)) == Result::changed);
    assert(field.text() == "a\xC3\xA9");
}

void focus_click_and_scene() {
    WidgetStyle style{};
    style.padding = 4;
    style.font_size = 12;
    TextField field(3, style);
    field.set_bounds({10, 20, 100, 30});
    field.set_cell_width(10);
    assert(field.set_text("A\xC3\xA9Z") == Result::changed);
    assert(field.hit_test(18) == 0);
    assert(field.hit_test(25) == 1);
    assert(field.hit_test(35) == 3);
    assert(field.hit_test(1000) == 4);
    const PointerEvent down{PointerEvent::Kind::down, {25, 25}, MouseButton::left};
    assert(field.handle(down) == Result::handled);
    assert(field.focused() && field.caret() == 1);
    const PointerEvent move{PointerEvent::Kind::move, {45, 25}, MouseButton::none};
    assert(field.handle(move) == Result::handled);
    assert(field.selection().begin == 1 && field.selection().end == 4);
    const PointerEvent up{PointerEvent::Kind::up, {45, 25}, MouseButton::left};
    assert(field.handle(up) == Result::handled);
    Scene scene;
    const bool painted = field.paint(scene);
    assert(painted && scene.complete());
    const auto commands = scene.commands();
    assert(commands.size() == 6);
    assert(std::holds_alternative<DrawRect>(commands[0]));
    assert(std::holds_alternative<PushClip>(commands[1]));
    assert(std::holds_alternative<DrawRect>(commands[2]));
    assert(std::get<DrawText>(commands[3]).text == "A\xC3\xA9Z");
    assert(std::holds_alternative<DrawRect>(commands[4]));
    assert(std::holds_alternative<PopClip>(commands[5]));
    field.set_focused(false);
    assert(field.handle(TextEvent{"ignored"}) == Result::unhandled);
    scene.clear();
    field.draw(scene);
    assert(scene.complete() && scene.commands().size() == 4);
    field.set_enabled(false);
    assert(field.handle(down) == Result::unhandled);
}

void composition() {
    TextField field(4);
    field.set_focused(true);
    assert(field.set_text("abc") == Result::changed);
    assert(field.set_selection(1, 2) == Result::handled);
    assert(field.begin_composition() == Result::handled);
    assert(field.update_composition("\xC3\xA9", 2) == Result::handled);
    assert(field.text() == "abc");
    Scene scene;
    field.draw(scene);
    bool found = false;
    for (const auto& command : scene.commands()) {
        if (const auto* text = std::get_if<DrawText>(&command)) {
            assert(text->text == "a\xC3\xA9" "c");
            found = true;
        }
    }
    assert(found && scene.complete());
    assert(field.commit_composition() == Result::changed);
    assert(field.text() == "a\xC3\xA9" "c");
    assert(field.begin_composition() == Result::handled);
    assert(field.update_composition("x", 1) == Result::handled);
    field.set_focused(false);
    assert(!field.composing());
    assert(field.commit_composition() == Result::unhandled);
}
} // namespace

int main() {
    unicode_editing();
    selection_and_errors();
    focus_click_and_scene();
    composition();
}
