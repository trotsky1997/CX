#include "cx/gpui/action_keymap.hpp"

#include <cassert>
#include <string>
#include <variant>

using namespace cx::gpui;

int main() {
    ActionKeymap map;
    int invoked = 0;
    std::string last;
    const auto handled = [&](const Action& action) {
        ++invoked;
        last = action.name;
        return DispatchResult{true, false};
    };

    map.bind("ctrl-f", Action{"find"});
    assert(!map.dispatch(InputEvent{TextEvent{"f"}}, 1, handled));
    assert(invoked == 0);
    assert(map.dispatch(InputEvent{KeyEvent{Key::f, true,
        static_cast<std::uint8_t>(Modifier::control), false}}, 1, handled));
    assert(last == "find");
    assert(!map.dispatch(InputEvent{KeyEvent{Key::f, false,
        static_cast<std::uint8_t>(Modifier::control), false}}, 1, handled));

    ActionKeymap::BindingOptions no_repeat;
    no_repeat.allow_repeat = false;
    map.bind("ctrl-g", Action{"once"}, no_repeat);
    assert(!map.dispatch(InputEvent{KeyEvent{Key::g, true,
        static_cast<std::uint8_t>(Modifier::control), true}}, 1, handled));
    assert(map.dispatch(InputEvent{KeyEvent{Key::g, true,
        static_cast<std::uint8_t>(Modifier::control), false}}, 1, handled));

    ActionKeymap::BindingOptions scoped;
    scoped.focus_view = 42;
    scoped.priority = 1;
    map.bind("ctrl-f", Action{"focused-find"}, scoped);
    assert(!map.dispatch(InputEvent{KeyEvent{Key::f, true,
        static_cast<std::uint8_t>(Modifier::control), false}}, 7, handled));
    assert(map.dispatch(InputEvent{KeyEvent{Key::f, true,
        static_cast<std::uint8_t>(Modifier::control), false}}, 42, handled));
    assert(last == "focused-find");

    const auto child = map.push_scope();
    map.bind("ctrl-f", Action{"nested-find"});
    assert(map.dispatch(InputEvent{KeyEvent{Key::f, true,
        static_cast<std::uint8_t>(Modifier::control), false}}, 42, handled));
    assert(last == "nested-find");
    assert(map.activate_scope(child));
    assert(map.pop_scope());
    assert(map.dispatch(InputEvent{KeyEvent{Key::f, true,
        static_cast<std::uint8_t>(Modifier::control), false}}, 42, handled));
    assert(last == "focused-find");

    ActionKeymap::BindingOptions release;
    release.trigger = ActionKeymap::Trigger::release;
    map.bind("ctrl-x", Action{"released"}, release);
    assert(!map.dispatch(InputEvent{KeyEvent{Key::x, true,
        static_cast<std::uint8_t>(Modifier::control), false}}, 42, handled));
    assert(map.dispatch(InputEvent{KeyEvent{Key::x, false,
        static_cast<std::uint8_t>(Modifier::control), false}}, 42, handled));
    assert(last == "released");
    assert(map.activate_scope(child)); // A popped scope remains a named scope.
    assert(map.dispatch(InputEvent{KeyEvent{Key::f,true,
        static_cast<std::uint8_t>(Modifier::control),false}},42,handled));
    assert(last=="nested-find");
    unsigned fallthrough=0;
    const auto fallback=[&](const Action& action) {
        ++fallthrough;
        return action.name=="focused-find"?DispatchResult{true,true}:DispatchResult{};
    };
    assert(map.dispatch(InputEvent{KeyEvent{Key::f,true,
        static_cast<std::uint8_t>(Modifier::control),false}},42,fallback));
    assert(fallthrough==2);
}
