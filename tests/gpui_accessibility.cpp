#include "../support/cx/gpui/accessibility.hpp"

#include <array>
#include <cassert>
#include <cstdint>

using cx::gpui::AccessibilityNode;
using cx::gpui::AccessibilityRole;
using cx::gpui::AccessibilityTree;
using cx::gpui::Rect;

static AccessibilityNode node(std::uint64_t id, std::uint64_t parent,
                              AccessibilityRole role, Rect bounds,
                              bool enabled = true, bool focused = false) {
    return {id, parent, role, bounds, "node", "", enabled, focused, false};
}

int main() {
    AccessibilityTree tree;
    const std::array initial{
        node(1, 0, AccessibilityRole::Window, Rect{0, 0, 100, 80}),
        node(2, 1, AccessibilityRole::Group, Rect{5, 5, 80, 60}),
        node(3, 2, AccessibilityRole::Button, Rect{10, 10, 30, 20}, true, true),
        node(4, 2, AccessibilityRole::Label, Rect{50, 10, 20, 10})
    };
    assert(tree.replace(initial));
    assert(tree.size() == 4);
    assert(tree.root() && tree.root()->id == 1);
    assert(tree.lookup(3) && tree.lookup(3)->focused);
    assert(tree.focus() && tree.focus()->id == 3);
    assert(tree.children(2).size() == 2);
    assert(tree.ordered().size() == 4);
    assert(tree.hit_test(15, 15) && tree.hit_test(15, 15)->id == 3);
    assert(tree.hit_test(70, 15) && tree.hit_test(70, 15)->id == 4);
    assert(tree.hit_test(99, 79) && tree.hit_test(99, 79)->id == 1);
    assert(tree.hit_test(100, 80) == nullptr);

    const std::array changed{
        node(10, 0, AccessibilityRole::Window, Rect{0, 0, 200, 100}),
        node(11, 10, AccessibilityRole::Button, Rect{120, 20, 40, 30})
    };
    assert(tree.replace(changed));
    assert(tree.root()->id == 10);
    assert(tree.lookup(1) == nullptr);
    assert(tree.hit_test(130, 25)->id == 11);

    const std::array duplicate{
        node(1, 0, AccessibilityRole::Window, Rect{0, 0, 1, 1}),
        node(1, 0, AccessibilityRole::Button, Rect{0, 0, 1, 1})
    };
    assert(!tree.replace(duplicate));
    const std::array missing_parent{
        node(1, 0, AccessibilityRole::Window, Rect{0, 0, 1, 1}),
        node(2, 99, AccessibilityRole::Button, Rect{0, 0, 1, 1})
    };
    assert(!tree.replace(missing_parent));
    const std::array cycle{
        node(1, 0, AccessibilityRole::Window, Rect{0, 0, 1, 1}),
        node(2, 3, AccessibilityRole::Group, Rect{0, 0, 1, 1}),
        node(3, 2, AccessibilityRole::Group, Rect{0, 0, 1, 1})
    };
    assert(!tree.replace(cycle));
    const std::array two_roots{
        node(1, 0, AccessibilityRole::Window, Rect{0, 0, 1, 1}),
        node(2, 0, AccessibilityRole::Group, Rect{0, 0, 1, 1})
    };
    assert(!tree.replace(two_roots));
    assert(tree.root()->id == 10);
    assert(tree.lookup(11) != nullptr);
}
