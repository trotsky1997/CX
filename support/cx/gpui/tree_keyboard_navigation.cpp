#include "tree_keyboard_navigation.hpp"

#include <algorithm>

namespace cx::gpui {

std::optional<std::size_t> TreeKeyboardNavigation::selected_index(
    const std::vector<TreeRow>& rows) const {
    const auto selected = model_.selection();
    if (!selected) return std::nullopt;
    const auto it = std::find_if(rows.begin(), rows.end(), [selected](const TreeRow& row) {
        return row.id == *selected;
    });
    if (it == rows.end()) return std::nullopt;
    return static_cast<std::size_t>(it - rows.begin());
}

void TreeKeyboardNavigation::remember_selection() {
    const auto rows = model_.visible_rows();
    last_index_ = selected_index(rows);
    last_selected_ = last_index_ ? model_.selection() : std::nullopt;
}

TreeKeyboardFocus TreeKeyboardNavigation::accessibility_focus() const {
    if (!focused_) return {false, std::nullopt};
    const auto rows = model_.visible_rows();
    return {true, selected_index(rows) ? model_.selection() : std::nullopt};
}

TreeKeyboardFocus TreeKeyboardNavigation::set_focused(bool focused) {
    focused_ = focused;
    return synchronize();
}

TreeKeyboardFocus TreeKeyboardNavigation::synchronize() {
    const auto rows = model_.visible_rows();
    if (!selected_index(rows) && !model_.selection() && last_selected_ &&
        !model_.contains(*last_selected_) && last_index_ && !rows.empty()) {
        const auto index = std::min(*last_index_, rows.size() - 1);
        (void)model_.select(rows[index].id);
    }
    remember_selection();
    return accessibility_focus();
}

TreeKeyboardResult TreeKeyboardNavigation::navigate(TreeNavigation command) {
    if (!focused_) return {false, false, false, accessibility_focus()};
    const auto before = model_.selection();
    (void)synchronize();
    const auto rows = model_.visible_rows();
    if (rows.empty()) return {false, before != model_.selection(), false, accessibility_focus()};

    const auto current = selected_index(rows);
    bool expansion_changed = false;
    if (current) {
        const auto& row = rows[*current];
        expansion_changed = row.has_children &&
            ((command == TreeNavigation::left && row.expanded) ||
             (command == TreeNavigation::right && !row.expanded));
    }
    const bool handled = model_.navigate(command);
    expansion_changed = expansion_changed && handled;
    remember_selection();
    return {handled, before != model_.selection(), expansion_changed, accessibility_focus()};
}

} // namespace cx::gpui
