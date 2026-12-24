#include "../support/cx/gpui/accessibility_win.hpp"

#include <cassert>
#include <type_traits>
#include <vector>

using namespace cx::gpui;

static_assert(msaa_role(AccessibilityRole::Window) == 0x09);
static_assert(msaa_role(AccessibilityRole::Group) == 0x14);
static_assert(msaa_role(AccessibilityRole::Label) == 0x29);
static_assert(msaa_role(AccessibilityRole::Button) == 0x2b);
static_assert(msaa_role(AccessibilityRole::TextInput) == 0x2a);
static_assert(msaa_role(AccessibilityRole::Checkbox) == 0x2c);
static_assert(msaa_role(AccessibilityRole::Slider) == 0x33);
static_assert(msaa_role(AccessibilityRole::Image) == 0x28);
static_assert(!std::is_copy_constructible_v<AccessibilitySnapshot>);

void gpui_accessibility_win_source_checks() {
    AccessibilityNode checkbox{};
    checkbox.role = AccessibilityRole::Checkbox;
    checkbox.focused = true;
    checkbox.checked = true;
    assert(msaa_state(checkbox) == (0x00100000 | 0x04 | 0x10));
    checkbox.enabled = false;
    assert(msaa_state(checkbox) == (0x01 | 0x10));
    checkbox.role = AccessibilityRole::Label;
    checkbox.enabled = true;
    assert(msaa_state(checkbox) == 0);

    std::vector<AccessibilityNode> nodes(3);
    nodes[0].id = 10;
    nodes[0].role = AccessibilityRole::Window;
    nodes[1].id = 20;
    nodes[1].parent = 10;
    nodes[1].role = AccessibilityRole::Button;
    nodes[1].label = "Apply";
    nodes[2].id = 30;
    nodes[2].parent = 10;
    nodes[2].role = AccessibilityRole::Checkbox;
    nodes[2].enabled = false;
    AccessibilityTree tree;
    const bool replaced = tree.replace(nodes);
    assert(replaced);
    if (!replaced) return;

    int calls = 0;
    AccessibilitySnapshot snapshot(tree, [&](const AccessibilityNode& node, const AccessibilityAction& action) {
        ++calls;
        return node.id == 20 && (std::holds_alternative<AccessibilityActivate>(action) ||
                                 std::holds_alternative<AccessibilityFocus>(action));
    });
    nodes[1].label = "Changed";
    const bool changed = tree.replace(nodes);
    assert(changed);
    assert(snapshot.tree()->find(20)->label == "Apply");
    const auto children = snapshot.tree()->children(10);
    assert(children.size() == 2 && children[0]->id == 20 && children[1]->id == 30);
    const bool activated = snapshot.dispatch(AccessibilityActivate{20});
    const bool focused = snapshot.dispatch(AccessibilityFocus{20});
    const bool disabled = snapshot.dispatch(AccessibilityActivate{30});
    const bool missing = snapshot.dispatch(AccessibilityActivate{99});
    assert(activated && focused && !disabled && !missing && calls == 2);
    snapshot.disconnect();
    const bool disconnected = snapshot.dispatch(AccessibilityActivate{20});
    assert(!snapshot.tree() && !disconnected && calls == 2);

    // Disconnecting inside the callback leaves the active dispatch valid.
    AccessibilitySnapshot* active{};
    AccessibilitySnapshot reentrant(tree, [&](const AccessibilityNode& node, const AccessibilityAction&) {
        active->disconnect();
        return node.id == 20;
    });
    active = &reentrant;
    const bool accepted = reentrant.dispatch(AccessibilityActivate{20});
    assert(accepted && !reentrant.tree());
}

#ifdef _WIN32
void gpui_accessibility_win_disconnected_source_checks() {
    WinAccessibility adapter;
    AccessibilityTree empty;
    const bool connected = adapter.connect(0, empty, {});
    assert(!connected);
    std::intptr_t result = 1;
    const bool handled = adapter.get_object(0, 0, 0, result);
    assert(!handled && result == 0);
    adapter.disconnect();
}
#endif
