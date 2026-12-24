#include "../support/cx/gpui/focus_scope.hpp"

#include <cassert>

using namespace cx::gpui;

namespace {

KeyEvent tab(bool shift = false, bool pressed = true, bool repeat = false) {
    return {Key::tab, pressed, shift ? static_cast<std::uint8_t>(Modifier::shift)
                                    : std::uint8_t{0}, repeat};
}

void keyboard_traversal() {
    FocusScope focus;
    focus.set_views({{0, true}, {11, true}, {12, false}, {13, true}, {11, true}});
    assert(focus.focused() == 0);
    assert(!focus.focus(12));
    assert(focus.handle_input(InputEvent{tab()}));
    assert(focus.focused() == 11);
    assert(focus.handle_key(tab()));
    assert(focus.focused() == 13);
    assert(focus.handle_key(tab(false, true, true)));
    assert(focus.focused() == 11);
    assert(focus.handle_key(tab(true)));
    assert(focus.focused() == 13);
    assert(!focus.handle_key(tab(false, false)));
    assert(!focus.handle_key({Key::tab, true, static_cast<std::uint8_t>(Modifier::control), false}));
    assert(!focus.handle_key({Key::enter, true, 0, false}));
    assert(!focus.handle_input(InputEvent{TextEvent{"\t"}}));
    assert(focus.focused() == 13);
    focus.blur();
    assert(focus.traverse(true));
    assert(focus.focused() == 13);
}

void changing_availability() {
    FocusScope focus;
    focus.set_views({{1, true}, {2, true}, {3, true}});
    assert(focus.focus(2));
    focus.set_views({{1, true}, {2, false}, {3, true}});
    assert(focus.focused() == 0);
    assert(focus.traverse());
    assert(focus.focused() == 1);
    assert(focus.traverse());
    assert(focus.focused() == 3);
    focus.set_views({{1, false}});
    assert(focus.focused() == 0);
    assert(!focus.traverse());
}

void nested_modal_restoration() {
    FocusScope focus;
    focus.set_views({{1, true}, {2, true}, {3, true}, {4, true}, {5, true}});
    assert(focus.focus(2));
    focus.push_scope({3, 4, 3, 0}, 4);
    assert(focus.depth() == 1 && focus.focused() == 4);
    assert(!focus.focus(1));
    assert(focus.traverse());
    assert(focus.focused() == 3);
    focus.push_scope({5});
    assert(focus.depth() == 2 && focus.focused() == 5);
    assert(focus.traverse(true));
    assert(focus.focused() == 5);
    assert(!focus.focus(3));
    assert(focus.pop_scope());
    assert(focus.focused() == 3);
    assert(focus.pop_scope());
    assert(focus.focused() == 2);
    assert(!focus.pop_scope());
}

void removed_restore_targets() {
    FocusScope focus;
    focus.set_views({{1, true}, {2, true}, {3, true}, {4, true}});
    assert(focus.focus(1));
    focus.push_scope({2, 3});
    focus.push_scope({4});
    focus.set_views({{2, false}, {3, true}, {4, true}});
    assert(focus.pop_scope());
    assert(focus.focused() == 3);
    assert(focus.set_scope_order({2}));
    assert(focus.focused() == 0);
    assert(!focus.traverse());
    assert(focus.pop_scope());
    assert(focus.focused() == 0);
    assert(!focus.set_scope_order({3}));
    assert(focus.traverse());
    assert(focus.focused() == 3);
}

void scope_relayout() {
    FocusScope focus;
    focus.set_views({{1, true}, {2, true}, {3, true}});
    assert(focus.focus(1));
    focus.push_scope({2, 3});
    assert(focus.focused() == 2);
    assert(focus.set_scope_order({3}));
    assert(focus.focused() == 3);
    assert(!focus.focus(2));
    focus.set_views({{1, true}, {2, true}});
    assert(focus.focused() == 0);
    focus.set_views({{1, true}, {2, true}, {3, true}});
    assert(focus.focused() == 3);
    assert(focus.pop_scope());
    assert(focus.focused() == 1);
}

} // namespace

int main() {
    keyboard_traversal();
    changing_availability();
    nested_modal_restoration();
    removed_restore_targets();
    scope_relayout();
}
