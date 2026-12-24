#include "../support/cx/gpui/menu_model.hpp"

#include <cassert>
#include <string>
#include <vector>

using cx::gpui::MenuItem;
using cx::gpui::MenuModel;

int main() {
    MenuModel menu({
        MenuItem::action("Open", "file.open", "Ctrl+O"),
        MenuItem::separator(),
        MenuItem::action("Unavailable", "file.unavailable", {}, false),
        MenuItem::submenu("Edit", {
            MenuItem::action("Copy", "edit.copy", "Ctrl+C", true, true),
            MenuItem::action("Paste", "edit.paste", "Ctrl+V")
        }),
        MenuItem::action("Quit", "app.quit")
    });

    assert(menu.selected_index() == 0);
    assert(menu.activate() == std::optional<std::string>{"file.open"});
    assert(menu.move_next());
    assert(menu.selected_index() == 3); // skips separator and disabled row
    assert(!menu.activate());           // submenu rows do not activate
    assert(menu.enter_submenu());
    assert(menu.selected_index() == 0);
    assert(menu.activate() == std::optional<std::string>{"edit.copy"});
    assert(menu.move_next());
    assert(menu.activate() == std::optional<std::string>{"edit.paste"});
    assert(menu.leave_submenu());
    assert(menu.selected_index() == 3);
    assert(menu.move_previous());
    assert(menu.selected_index() == 0);
    assert(menu.move_previous());
    assert(menu.selected_index() == 4);

    MenuModel empty({MenuItem::separator(),
                     MenuItem::action("Disabled", "x", {}, false)});
    assert(!empty.selected_index());
    assert(!empty.move_next());
    assert(!empty.activate());
    assert(!empty.enter_submenu());
    assert(!empty.leave_submenu());
}
