#pragma once

#include "accessibility_actions.hpp"
#include "element_tree.hpp"

#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace cx::gpui {

// IDs must be stable, nonzero application-assigned values. Every element,
// including text elements, must have a unique declarative string ID.
struct ElementAccessibilityMetadata {
    std::uint64_t id{};
    std::optional<AccessibilityRole> role;
    std::string label;
    std::string value;
    bool focusable{};
    bool checked{};
    // Names registered with Element::on_action or capture_action.
    // Element does not expose its handlers, so callers supply these names.
    std::string activate_action;
    std::string value_action;
    bool selected{};
    bool expanded{};
    std::optional<AccessibilityTextSelection> text_selection;
};

using ElementAccessibilityMetadataLookup =
    std::function<std::optional<ElementAccessibilityMetadata>(const Element&)>;

// Typed actions and value changes need an application-specific payload.
using ElementAccessibilityActionFactory =
    std::function<std::optional<Action>(std::string_view, const AccessibilityAction&)>;

struct ElementAccessibilitySnapshot {
    AccessibilityTree tree;
    struct Route {
        std::string element_id;
        bool focusable{};
        std::string activate_action;
        std::string value_action;
    };
    std::unordered_map<std::uint64_t, Route> routes;
};

// The root must be the same structure used to construct the laid-out tree.
// The tree-only overload below borrows that retained structure directly.
[[nodiscard]] inline ElementAccessibilitySnapshot build_element_accessibility(
    const Element& root, const ElementTree& elements,
    const ElementAccessibilityMetadataLookup& metadata) {
    if (!metadata) throw std::invalid_argument("accessibility metadata lookup is required");
    ElementAccessibilitySnapshot result;
    std::vector<AccessibilityNode> nodes;
    const auto focused = elements.focused_id();

    const auto visit = [&](const auto& self, const Element& element,
                           std::uint64_t parent, bool enabled) -> void {
        const auto& style = element.style();
        if (!style.visible || !style.display) return;
        enabled = enabled && style.enabled;
        if (element.id().empty())
            throw std::invalid_argument("accessibility elements require explicit IDs");
        const auto bounds = elements.clipped_bounds(element.id());
        if (!bounds) throw std::invalid_argument("element is absent from layout tree");
        const auto info = metadata(element);
        if (!info || !info->id)
            throw std::invalid_argument("element requires a nonzero accessibility ID");

        AccessibilityRole role;
        if (!parent) role = AccessibilityRole::Window;
        else if (info->role) role = *info->role;
        else if (element.kind() == Element::Kind::text) role = AccessibilityRole::Label;
        else if (element.kind() == Element::Kind::image) role = AccessibilityRole::Image;
        else throw std::invalid_argument("container and custom elements require an explicit role");

        if (!result.routes.emplace(info->id, ElementAccessibilitySnapshot::Route{
                element.id(), info->focusable, info->activate_action, info->value_action}).second)
            throw std::invalid_argument("duplicate accessibility ID");
        const std::string label = !info->label.empty() ? info->label :
            (element.kind() == Element::Kind::text ? element.text_value() : std::string{});
        nodes.push_back({info->id, parent, role, *bounds, label, info->value,
                         enabled, enabled && focused == element.id(), info->checked, info->selected, info->expanded,
                         info->text_selection});
        for (const auto& child : element.child_elements())
            self(self, child, info->id, enabled);
    };
    visit(visit, root, 0, true);
    if (!result.tree.replace(nodes))
        throw std::invalid_argument("invalid accessibility tree");
    return result;
}

[[nodiscard]] inline ElementAccessibilitySnapshot build_element_accessibility(
    const ElementTree& elements,const ElementAccessibilityMetadataLookup& metadata) {
    return build_element_accessibility(elements.root(),elements,metadata);
}

// Dispatch on the UI thread against the same ElementTree used for the snapshot.
// Rebuild the snapshot after layout, focus or application state changes.
[[nodiscard]] inline AccessibilityActionResult dispatch_element_accessibility_action(
    ElementTree& elements, const ElementAccessibilitySnapshot& snapshot,
    const AccessibilityAction& request,
    const ElementAccessibilityActionFactory& make_action = {}) {
    return dispatch_accessibility_action(snapshot.tree, request,
        [&](const AccessibilityNode& node, const AccessibilityAction& action) {
            const auto it = snapshot.routes.find(node.id);
            if (it == snapshot.routes.end()) return false;
            const auto& route = it->second;
            if (!elements.bounds(route.element_id)) return false;
            if (std::holds_alternative<AccessibilityFocus>(action))
                return route.focusable && elements.focus(route.element_id);

            const auto* selection = std::get_if<AccessibilitySelectionChange>(&action);
            const bool value_change = std::holds_alternative<AccessibilityValueChange>(action);
            if (selection && selection->mode == SelectionChangeMode::Replace && node.selected) return true;
            if (selection && node.role == AccessibilityRole::MenuItem && selection->mode == SelectionChangeMode::Replace)
                return route.focusable && elements.focus(route.element_id);
            const bool replace_selection = selection && selection->mode == SelectionChangeMode::Replace;
            const AccessibilityAction routed = replace_selection ? AccessibilityAction(AccessibilityActivate{node.id}) : action;
            const auto& name = value_change ? route.value_action : route.activate_action;
            if (!name.empty()) {
                if (!make_action || !route.focusable) return false;
                auto typed = make_action(name, routed);
                if (!typed || typed->name != name || !elements.focus(route.element_id)) return false;
                const auto dispatched = elements.dispatch_action(*typed);
                return dispatched.handled;
            }
            if (value_change || (selection && !replace_selection) || !route.focusable || !elements.focus(route.element_id)) return false;
            // Reuse the element tree's keyboard click routing.
            KeyEvent key{};
            key.key = Key::enter;
            key.pressed = true;
            return elements.dispatch(InputEvent{key}).handled;
        });
}

} // namespace cx::gpui
