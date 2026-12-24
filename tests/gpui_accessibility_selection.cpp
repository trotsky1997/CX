#include "../support/cx/gpui/accessibility.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <initializer_list>

using cx::gpui::AccessibilityNode;
using cx::gpui::AccessibilityRole;
using cx::gpui::AccessibilityTree;

static AccessibilityNode node(std::uint64_t id, std::uint64_t parent,
                              AccessibilityRole role, bool selected = false,
                              bool enabled = true) {
    AccessibilityNode result;
    result.id = id;
    result.parent = parent;
    result.role = role;
    result.selected = selected;
    result.enabled = enabled;
    return result;
}

static void expect_selection(const AccessibilityTree& tree, std::uint64_t parent,
                             std::initializer_list<std::uint64_t> expected) {
    const auto selected = tree.selected_children(parent);
    assert(selected.size() == expected.size());
    std::size_t i = 0;
    for (const auto id : expected) {
        assert(selected[i] == tree.find(id));
        assert(selected[i]->id == id);
        assert(selected[i]->parent == parent);
        assert(selected[i]->selected);
        ++i;
    }
}

int main() {
    AccessibilityTree tree;
    expect_selection(tree, 0, {});
    expect_selection(tree, 999, {});

    // Input order determines sibling order, even when parents appear later.
    const std::array initial{
        node(40, 2, AccessibilityRole::Option, true, false),
        node(3, 1, AccessibilityRole::ListBox),
        node(50, 40, AccessibilityRole::Option, true),
        node(1, 0, AccessibilityRole::Window),
        node(20, 2, AccessibilityRole::Option),
        node(2, 1, AccessibilityRole::ListBox, true),
        node(10, 2, AccessibilityRole::Option, true),
        node(60, 3, AccessibilityRole::Option, true)
    };
    const bool initial_ok = tree.replace(initial);
    assert(initial_ok);
    if (!initial_ok) return 1;

    expect_selection(tree, 1, {2});
    expect_selection(tree, 2, {40, 10});
    expect_selection(tree, 3, {60});
    expect_selection(tree, 40, {50});
    expect_selection(tree, 50, {});
    expect_selection(tree, 999, {});
    assert(!tree.find(40)->enabled && tree.find(40)->selected);
    assert(!tree.find(20)->selected);
    assert(tree.size() == initial.size());
    expect_selection(tree, 2, {40, 10});

    // Refresh changes selection and order, and removes old children.
    const std::array refreshed{
        node(1, 0, AccessibilityRole::Window),
        node(2, 1, AccessibilityRole::ListBox),
        node(10, 2, AccessibilityRole::Option),
        node(20, 2, AccessibilityRole::Option, true, false),
        node(70, 2, AccessibilityRole::Option, true),
        node(80, 70, AccessibilityRole::Option, true)
    };
    const bool refreshed_ok = tree.replace(refreshed);
    assert(refreshed_ok);
    if (!refreshed_ok) return 1;
    expect_selection(tree, 1, {});
    expect_selection(tree, 2, {20, 70});
    expect_selection(tree, 70, {80});
    expect_selection(tree, 40, {});
    assert(!tree.find(40));
    assert(!tree.find(50));
    assert(!tree.find(10)->selected);
    assert(!tree.find(20)->enabled && tree.find(20)->selected);

    // A rejected replacement leaves the current selection intact.
    const std::array invalid{
        node(1, 0, AccessibilityRole::Window),
        node(90, 999, AccessibilityRole::Option, true)
    };
    const bool invalid_ok = tree.replace(invalid);
    assert(!invalid_ok);
    if (invalid_ok) return 1;
    expect_selection(tree, 2, {20, 70});

    const std::array cleared{
        node(1, 0, AccessibilityRole::Window),
        node(2, 1, AccessibilityRole::ListBox),
        node(20, 2, AccessibilityRole::Option)
    };
    const bool cleared_ok = tree.replace(cleared);
    assert(cleared_ok);
    if (!cleared_ok) return 1;
    expect_selection(tree, 2, {});
    expect_selection(tree, 70, {});
}
