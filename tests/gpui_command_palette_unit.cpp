#include "../support/cx/gpui/command_palette.hpp"

#include <cassert>
#include <string>

int main() {
    using cx::gpui::CommandPalette;

    CommandPalette palette(4, 8);
    assert(palette.register_action({"open-file", "Open File", "Ctrl+O", "workspace"}));
    assert(palette.register_action({"format", "Format Document", "Shift+Alt+F", "editor"}));
    assert(palette.register_action({"find", "Find", "Ctrl+F", "editor"}));
    assert(palette.register_action({"fold", "Fold All", "", "editor"}));
    assert(!palette.register_action({"find", "Duplicate", "", ""}));
    assert(!palette.register_action({"extra", "Extra", "", ""}));

    assert(palette.size() == 4);
    assert(palette.visible_at(0)->id == "open-file");
    assert(palette.set_query("fo"));
    assert(palette.size() == 2);
    assert(palette.visible_at(0)->id == "format"); // title prefix
    assert(palette.visible_at(1)->id == "fold");   // title subsequence

    palette.move_selection(-1);
    assert(palette.selection() == 1);
    const auto chosen = palette.select();
    assert(chosen && *chosen == "fold");

    assert(palette.set_query("CTRL"));
    assert(palette.size() == 2); // case-insensitive shortcut prefix/subsequence
    assert(palette.visible_at(0)->id == "open-file");
    assert(palette.visible_at(1)->id == "find");
    assert(!palette.set_query("123456789"));
    assert(palette.query() == "CTRL");

    assert(palette.set_query("missing"));
    assert(palette.empty());
    assert(!palette.selection());
    assert(!palette.select());
    palette.move_selection(1);
    assert(!palette.selection());
}
