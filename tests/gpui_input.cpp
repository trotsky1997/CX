#include "cx/gpui/input.hpp"

#include <cassert>
#include <vector>

int main() {
    using cx::gpui::FocusManager;

    FocusManager manager;
    assert(!manager.traverse());
    assert(manager.focused() == 0);

    manager.set_views({{1, true}, {2, true}, {3, true}});
    assert(manager.focus(2));
    manager.set_views({{1, true}, {2, false}, {3, true}});
    assert(manager.focused() == 0); // disabling the focused view clears focus

    assert(manager.traverse());
    assert(manager.focused() == 1);
    assert(manager.traverse());
    assert(manager.focused() == 3);
    assert(manager.traverse());
    assert(manager.focused() == 1); // forward wraps
    assert(manager.traverse(true));
    assert(manager.focused() == 3); // reverse wraps

    assert(manager.capture(3));
    assert(manager.captured() == 3);
    manager.set_views({{1, true}});
    assert(manager.captured() == 0); // removing a captured view clears capture
    assert(!manager.capture(0));
    assert(!manager.capture(3));

    manager.set_views({{1, true}, {2, true}});
    assert(manager.capture(2));
    manager.release_capture();
    assert(manager.captured() == 0);

    manager.focus(1);
    manager.set_views({{2, true}});
    assert(manager.focused() == 0); // removing a focused view clears focus
    manager.blur();
    assert(manager.focused() == 0);
}
