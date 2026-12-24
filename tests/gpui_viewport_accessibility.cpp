#include "cx/gpui/viewport_accessibility.hpp"

#include <cassert>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

using namespace cx::gpui;

namespace {

void fixed_rows_clip_and_preserve_state() {
    VirtualListModel model(20, 10, 25, 3);
    model.set_scroll_offset(15);
    const ViewportItemLookup lookup = [](std::size_t i) {
        return ViewportItemAccessibility{100 + i, "row " + std::to_string(i), true};
    };
    const Rect viewport{7, 30, 80, 25};
    const auto nodes = project_viewport_accessibility(
        model, viewport, 1, lookup, {std::size_t{12}, std::size_t{0}, true});
    assert(nodes.size() == 5);
    assert(nodes[0].id == 100 && nodes[0].selected);
    assert(nodes[0].bounds.width == 0 && nodes[0].bounds.height == 0);
    assert(nodes[1].id == 101 && nodes[1].parent == 1);
    assert(nodes[1].role == AccessibilityRole::Option);
    assert(nodes[1].bounds.x == 7 && nodes[1].bounds.y == 30);
    assert(nodes[1].bounds.width == 80 && nodes[1].bounds.height == 5);
    assert(nodes[2].bounds.y == 35 && nodes[2].bounds.height == 10);
    assert(nodes[3].bounds.y == 45 && nodes[3].bounds.height == 10);
    assert(nodes[4].id == 112 && nodes[4].focused);
    assert(nodes[4].bounds.height == 0);

    AccessibilityTree tree;
    std::vector<AccessibilityNode> all;
    AccessibilityNode root;
    root.id = 1;
    root.role = AccessibilityRole::Window;
    all.push_back(root);
    AccessibilityNode list;
    list.id = 2;
    list.parent = 1;
    list.role = AccessibilityRole::ListBox;
    all.push_back(list);
    for (auto node : nodes) {
        node.parent = 2;
        all.push_back(node);
    }
    const bool replaced = tree.replace(all);
    assert(replaced);
    assert(tree.focused() && tree.focused()->id == 112);
    assert(tree.find(100) && tree.find(100)->selected);
}

void variable_rows_keep_identity_after_reorder() {
    VariableRowListModel model({{11, 10}, {22, 20}, {33, 15}}, 12, 2);
    const bool selected = model.select(33);
    assert(selected);
    model.set_scroll_offset(0);
    const auto before = project_viewport_accessibility(model, {0, 0, 50, 12}, 1, 22);
    assert(before.size() == 3);
    assert(before[1].id == 22 && before[1].focused);
    assert(before[1].bounds.height == 2);
    assert(before[2].id == 33 && before[2].selected && before[2].bounds.height == 0);
    const bool reordered = model.set_rows({{33, 15}, {11, 10}, {22, 20}});
    assert(reordered);
    model.set_scroll_offset(0);
    const auto after = project_viewport_accessibility(model, {0, 0, 50, 12}, 1, 22);
    assert(after.size() == 2);
    assert(after[0].id == 33 && after[0].selected && after[0].bounds.height == 12);
    assert(after[1].id == 22 && after[1].focused && after[1].bounds.height == 0);
}

void empty_and_zero_viewports() {
    const ViewportItemLookup lookup = [](std::size_t i) {
        return ViewportItemAccessibility{10 + i, {}, true};
    };
    VirtualListModel empty;
    assert(project_viewport_accessibility(empty, {0, 0, 20, 20}, 1, lookup,
                                          {0, 0, true}).empty());
    VariableRowListModel variable;
    assert(project_viewport_accessibility(variable, {0, 0, 20, 20}, 1).empty());
    VirtualListModel model(3, 10, 20);
    const auto retained = project_viewport_accessibility(model, {0, 0, 0, 20}, 1,
                                                         lookup, {1, 1, true});
    assert(retained.size() == 1 && retained[0].focused && retained[0].selected);
    assert(retained[0].bounds.height == 0);
}

void reject_invalid_ids_and_disable_focus() {
    VirtualListModel model(3, 10, 30);
    bool rejected = false;
    try {
        (void)project_viewport_accessibility(model, {0, 0, 20, 30}, 1,
            [](std::size_t) { return ViewportItemAccessibility{2, {}, true}; });
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);
    const auto nodes = project_viewport_accessibility(model, {0, 0, 20, 30}, 1,
        [](std::size_t i) { return ViewportItemAccessibility{10 + i, {}, false}; },
        {0, 0, true});
    assert(nodes.size() == 3 && !nodes[0].focused && !nodes[0].enabled && nodes[0].selected);
}

} // namespace

int main() {
    fixed_rows_clip_and_preserve_state();
    variable_rows_keep_identity_after_reorder();
    empty_and_zero_viewports();
    reject_invalid_ids_and_disable_focus();
}
