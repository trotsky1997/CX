#include "../support/cx/gpui/accessibility_actions.hpp"

#include <cassert>
#include <string>
#include <vector>

using namespace cx::gpui;

int main() {
    AccessibilityTree tree;
    const std::vector<AccessibilityNode> nodes{
        {1, 0, AccessibilityRole::Window, {}, "window"},
        {2, 1, AccessibilityRole::Button, {}, "Run"},
        {3, 1, AccessibilityRole::TextInput, {}, "Name"},
        {4, 1, AccessibilityRole::Label, {}, "Caption", {}, false}
    };
    assert(tree.replace(nodes));

    int calls = 0;
    AccessibilityAction last_action;
    AccessibilityActionCallback callback = [&](const AccessibilityNode& node,
                                                const AccessibilityAction& action) {
        ++calls;
        assert(node.id == 2 || node.id == 3);
        last_action = action;
        return true;
    };

    assert(std::holds_alternative<std::monostate>(dispatch_accessibility_action(
        tree, AccessibilityActivate{2}, callback)));
    assert(std::holds_alternative<std::monostate>(dispatch_accessibility_key(
        tree, 2, KeyEvent{Key::enter, true}, callback)));
    assert(calls == 2);
    assert(std::holds_alternative<AccessibilityActivate>(last_action));

    assert(std::holds_alternative<std::monostate>(dispatch_accessibility_action(
        tree, AccessibilityValueChange{3, "Ada"}, callback)));
    assert(std::get<AccessibilityValueChange>(last_action).value == "Ada");

    const auto missing = dispatch_accessibility_action(tree, AccessibilityFocus{99}, callback);
    assert(std::get<AccessibilityActionError>(missing).code ==
           AccessibilityActionErrorCode::MissingNode);
    const auto unsupported = dispatch_accessibility_action(tree, AccessibilityActivate{3}, callback);
    assert(std::get<AccessibilityActionError>(unsupported).code ==
           AccessibilityActionErrorCode::UnsupportedRole);
    const auto disabled = dispatch_accessibility_action(tree, AccessibilityFocus{4}, callback);
    assert(std::get<AccessibilityActionError>(disabled).code ==
           AccessibilityActionErrorCode::DisabledNode);
    assert(calls == 3);
}
