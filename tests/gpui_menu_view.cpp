#include "../support/cx/gpui/menu_view.hpp"

#include <cassert>
#include <string>
#include <variant>
#include <vector>

using namespace cx::gpui;

int main() {
    using Kind = PointerEvent::Kind;
    MenuModel menu({
        MenuItem::action("Open", "file.open", "Ctrl+O"),
        MenuItem::separator(),
        MenuItem::action("Unavailable", "file.disabled", {}, false),
        MenuItem::submenu("View", {MenuItem::action("Grid", "view.grid", {}, true, true)}),
        MenuItem::action("Close", "file.close")
    });
    std::vector<std::string> actions;
    MenuView view(std::move(menu), [&](ViewId target, const Action& action) {
        assert(target == 42);
        const auto* context = action.get<MenuActionContext>();
        assert(context && context->target == 42 && context->context == "editor");
        actions.push_back(action.name);
    });
    Scene scene;
    assert(!view.is_open());
    assert(view.draw(scene));
    assert(scene.commands().empty());
    assert(view.handle_key({Key::down, true}, {10, 20}, {42, "editor"}));
    assert(view.is_open());
    assert(view.model().selected_index() == 0);
    assert(view.draw(scene));
    bool label = false, shortcut = false, divider = false;
    for (const auto& command : scene.commands()) {
        if (const auto* text = std::get_if<DrawText>(&command)) {
            label |= text->text == "Open";
            shortcut |= text->text == "Ctrl+O";
        }
        divider |= std::holds_alternative<DrawRect>(command);
    }
    assert(label && shortcut && divider);
    const auto separator = *view.row_bounds(1);
    assert(view.handle_pointer({Kind::down, {separator.x + 1, separator.y + 1}, MouseButton::left}));
    assert(view.handle_pointer({Kind::up, {separator.x + 1, separator.y + 1}, MouseButton::left}));
    assert(actions.empty());
    assert(view.handle_key({Key::down, true}));
    assert(view.model().selected_index() == 3);
    assert(view.handle_key({Key::right, true}));
    scene.clear();
    assert(view.draw(scene));
    bool checked = false;
    for (const auto& command : scene.commands()) {
        if (const auto* text = std::get_if<DrawText>(&command)) checked |= text->text == "\u2713";
    }
    assert(checked);
    assert(view.handle_key({Key::escape, true}));
    assert(view.is_open() && view.model().selected_index() == 3);
    assert(view.handle_key({Key::right, true}));
    assert(view.handle_key({Key::enter, true}));
    assert(!view.is_open() && actions.size() == 1 && actions[0] == "view.grid");
    view.open({10, 20}, {42, "editor"});
    assert(view.handle_key({Key::end, true}));
    assert(view.model().selected_index() == 4);
    assert(view.handle_key({Key::home, true}));
    assert(view.model().selected_index() == 0);
    const auto first = *view.row_bounds(0);
    const Point point{first.x + 2, first.y + 2};
    assert(view.handle_pointer({Kind::down, point, MouseButton::left}));
    view.replace_model(MenuModel({MenuItem::action("Save", "file.save")}));
    assert(view.handle_pointer({Kind::up, point, MouseButton::left}));
    assert(actions.size() == 1);
    assert(view.handle_pointer({Kind::down, point, MouseButton::left}));
    assert(view.handle_pointer({Kind::up, point, MouseButton::left}));
    assert(!view.is_open() && actions.size() == 2 && actions[1] == "file.save");
    view.open({0, 0}, {42, "editor"});
    assert(!view.handle_pointer({Kind::down, {-1, -1}, MouseButton::left}));
    assert(!view.is_open());
    view.open({0, 0});
    Scene limited(1);
    assert(!view.draw(limited));
    view.replace_model(MenuModel({MenuItem::separator(), MenuItem::action("Off", "off", {}, false)}));
    assert(!view.model().selected_index());
    assert(view.handle_key({Key::enter, true}));
    assert(view.is_open());
    assert(view.handle_key({Key::escape, true}));
    assert(!view.is_open());
}
