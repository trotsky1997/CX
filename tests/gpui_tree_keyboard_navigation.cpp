#include "../support/cx/gpui/tree_keyboard_navigation.hpp"

#include <cassert>

using namespace cx::gpui;

namespace {

void populate(TreeModel& model) {
    const bool root = model.add(1, 0, "root");
    const bool branch = model.add(2, 1, "branch");
    const bool child = model.add(3, 2, "child");
    const bool sibling = model.add(4, 1, "sibling");
    assert(root && branch && child && sibling);
}

void visible_navigation_and_focus() {
    TreeModel model;
    populate(model);
    TreeKeyboardNavigation controller(model);
    assert(!controller.navigate(TreeNavigation::down).handled);
    const auto focus = controller.set_focused(true);
    assert(focus.tree_focused && !focus.row);
    auto result = controller.navigate(TreeNavigation::home);
    assert(result.handled && result.selection_changed && result.accessibility_focus.row == 1);
    result = controller.navigate(TreeNavigation::down);
    assert(result.accessibility_focus.row == 2);
    result = controller.navigate(TreeNavigation::left);
    assert(result.expansion_changed && !result.selection_changed && result.accessibility_focus.row == 2);
    result = controller.navigate(TreeNavigation::down);
    assert(result.accessibility_focus.row == 4);
    result = controller.navigate(TreeNavigation::up);
    assert(result.accessibility_focus.row == 2);
    result = controller.navigate(TreeNavigation::right);
    assert(result.expansion_changed && result.accessibility_focus.row == 2);
    result = controller.navigate(TreeNavigation::right);
    assert(result.selection_changed && !result.expansion_changed && result.accessibility_focus.row == 3);
    result = controller.navigate(TreeNavigation::left);
    assert(result.accessibility_focus.row == 2);
    result = controller.navigate(TreeNavigation::end);
    assert(result.accessibility_focus.row == 4);
    assert(!controller.navigate(TreeNavigation::down).handled);
    const auto blurred = controller.set_focused(false);
    assert(!blurred.tree_focused && !blurred.row && model.selection() == 4);
}

void model_changes_preserve_ids() {
    TreeModel model;
    populate(model);
    TreeKeyboardNavigation controller(model);
    (void)controller.set_focused(true);
    (void)controller.navigate(TreeNavigation::end);
    const bool added = model.add(5, 2, "another child");
    assert(added);
    const auto after_add = controller.synchronize();
    assert(after_add.row == 4);
    const bool selected = model.select(3);
    assert(selected);
    (void)controller.synchronize();
    const bool collapsed = model.collapse(2);
    assert(collapsed);
    const auto after_collapse = controller.synchronize();
    assert(after_collapse.row == 2);
    const bool removed = model.remove(2);
    assert(removed);
    const auto after_remove = controller.synchronize();
    assert(after_remove.row == 4);
    const bool cleared = model.remove(1);
    assert(cleared);
    const auto empty = controller.synchronize();
    assert(empty.tree_focused && !empty.row);
    assert(!controller.navigate(TreeNavigation::home).handled);
}

void initial_direction_and_boundaries() {
    TreeModel model;
    populate(model);
    TreeKeyboardNavigation controller(model);
    (void)controller.set_focused(true);
    auto result = controller.navigate(TreeNavigation::up);
    assert(result.accessibility_focus.row == 4);
    result = controller.navigate(TreeNavigation::home);
    assert(result.accessibility_focus.row == 1);
    assert(!controller.navigate(TreeNavigation::up).handled);
    assert(!controller.navigate(TreeNavigation::left).expansion_changed == false);
    result = controller.navigate(TreeNavigation::end);
    assert(result.accessibility_focus.row == 1);
}

} // namespace

int main() {
    visible_navigation_and_focus();
    model_changes_preserve_ids();
    initial_direction_and_boundaries();
}
