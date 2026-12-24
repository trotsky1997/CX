#include "../support/cx/gpui/accessibility_updates.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <variant>
#include <vector>

using namespace cx::gpui;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::abort();
    }
}

AccessibilityNode node(std::uint64_t id, std::uint64_t parent,
                       AccessibilityRole role, const char* label) {
    AccessibilityNode result;
    result.id = id;
    result.parent = parent;
    result.role = role;
    result.label = label;
    return result;
}

AccessibilityTree make_tree(const std::vector<AccessibilityNode>& nodes) {
    AccessibilityTree tree;
    require(tree.replace(nodes), "valid tree rejected");
    return tree;
}

const AccessibilityNodeChange* find_change(const AccessibilityUpdate& update,
                                           std::uint64_t id,
                                           AccessibilityChangeKind kind) {
    for (const auto& change : update.nodes)
        if (change.node_id == id && change.kind == kind) return &change;
    return nullptr;
}

bool error_is(const AccessibilityActionResult& result, AccessibilityActionErrorCode code) {
    const auto* error = std::get_if<AccessibilityActionError>(&result);
    return error && error->code == code;
}

void test_transitions() {
    auto root = node(1, 0, AccessibilityRole::Window, "Window");
    auto list = node(2, 1, AccessibilityRole::ListBox, "Choices");
    auto first = node(3, 2, AccessibilityRole::Option, "First");
    auto second = node(4, 2, AccessibilityRole::Option, "Second");
    first.focused = true;
    first.selected = true;
    AccessibilityUpdates updates(8);
    auto original = make_tree({root, list, first, second});
    unsigned calls = 0;
    auto callback = [&calls](const AccessibilityNode&, const AccessibilityAction&) {
        ++calls;
        return true;
    };
    auto initial = updates.replace(original, callback);
    require(initial && initial->nodes.size() == 4, "initial additions missing");
    require(initial->focus && initial->focus->previous == 0 && initial->focus->current == 3,
            "initial focus missing");
    auto old_view = updates.view();
    require(old_view.tree && old_view.tree->focused()->id == 3, "snapshot focus incorrect");
    require(std::holds_alternative<std::monostate>(updates.dispatch(old_view.revision, AccessibilityActivate{3})),
            "current activation failed");

    first.focused = false;
    first.selected = false;
    second.focused = true;
    second.selected = true;
    second.label = "Renamed";
    second.value = "42";
    second.expanded = true;
    auto next = make_tree({root, list, second, first});
    auto transition = updates.replace(next, callback);
    require(transition && transition->focus && transition->focus->previous == 3 &&
            transition->focus->current == 4, "identity focus transition missing");
    const auto* list_change = find_change(*transition, 2, AccessibilityChangeKind::updated);
    const auto* first_change = find_change(*transition, 3, AccessibilityChangeKind::updated);
    const auto* second_change = find_change(*transition, 4, AccessibilityChangeKind::updated);
    require(list_change && has_property(list_change->properties, AccessibilityProperty::children),
            "reordering not reported");
    require(first_change && has_property(first_change->properties, AccessibilityProperty::state),
            "deselection not reported");
    require(second_change && has_property(second_change->properties, AccessibilityProperty::name) &&
            has_property(second_change->properties, AccessibilityProperty::value) &&
            has_property(second_change->properties, AccessibilityProperty::state),
            "property changes missing");
    require(old_view.tree->focused()->id == 3, "old snapshot mutated");
    require(error_is(updates.dispatch(old_view.revision, AccessibilityActivate{3}),
                     AccessibilityActionErrorCode::StaleSnapshot), "stale action accepted");
    require(calls == 1, "stale action reached callback");

    auto removed = make_tree({root, list, first});
    auto removal = updates.replace(removed, callback);
    require(removal && find_change(*removal, 4, AccessibilityChangeKind::removed), "removal missing");
    require(removal->focus && removal->focus->previous == 4 && removal->focus->current == 0,
            "focus loss missing");
    auto current = updates.view();
    require(error_is(updates.dispatch(current.revision, AccessibilityActivate{4}),
                     AccessibilityActionErrorCode::MissingNode), "removed node dispatched");
    updates.disconnect();
    require(!updates.view().tree, "disconnect retained tree");
    require(error_is(updates.dispatch(current.revision, AccessibilityActivate{3}),
                     AccessibilityActionErrorCode::StaleSnapshot), "disconnected action accepted");
    require(updates.replace(removed, callback).has_value(), "reconnect failed");
    require(error_is(updates.dispatch(current.revision, AccessibilityActivate{3}),
                     AccessibilityActionErrorCode::StaleSnapshot), "reconnect revived stale action");
}

void test_bounds_and_reparent() {
    auto root = node(1, 0, AccessibilityRole::Window, "Window");
    auto a = node(2, 1, AccessibilityRole::Group, "A");
    auto b = node(3, 1, AccessibilityRole::Group, "B");
    auto child = node(4, 2, AccessibilityRole::Button, "Child");
    AccessibilityUpdates updates(4);
    auto tree = make_tree({root, a, b, child});
    require(updates.replace(tree, {}).has_value(), "initial bounded tree rejected");
    auto revision = updates.view().revision;
    auto extra = node(5, 1, AccessibilityRole::Label, "Extra");
    auto oversized = make_tree({root, a, b, child, extra});
    require(!updates.replace(oversized, {}), "oversized tree accepted");
    require(updates.view().revision == revision, "failed update changed revision");
    AccessibilityTree empty;
    require(!updates.replace(empty, {}), "empty tree accepted");
    child.parent = 3;
    auto moved = make_tree({root, a, b, child});
    auto change = updates.replace(moved, {});
    require(change.has_value(), "reparent failed");
    const auto* moved_child = find_change(*change, 4, AccessibilityChangeKind::updated);
    const auto* old_parent = find_change(*change, 2, AccessibilityChangeKind::updated);
    const auto* new_parent = find_change(*change, 3, AccessibilityChangeKind::updated);
    require(moved_child && has_property(moved_child->properties, AccessibilityProperty::parent) &&
            old_parent && has_property(old_parent->properties, AccessibilityProperty::children) &&
            new_parent && has_property(new_parent->properties, AccessibilityProperty::children),
            "reparent changes missing");
    auto unchanged = updates.replace(moved, {});
    require(unchanged && unchanged->nodes.empty() && !unchanged->focus && unchanged->locations_refreshed,
            "unchanged tree produced property events");
}

void test_reentrant_dispatch() {
    auto root = node(1, 0, AccessibilityRole::Window, "Window");
    auto button = node(2, 1, AccessibilityRole::Button, "Button");
    auto tree = make_tree({root, button});
    AccessibilityUpdates updates;
    auto initial = updates.replace(tree, [&updates](const AccessibilityNode& n, const AccessibilityAction&) {
        updates.disconnect();
        return n.id == 2 && n.label == "Button";
    });
    require(initial.has_value(), "reentrant setup failed");
    require(std::holds_alternative<std::monostate>(updates.dispatch(initial->revision, AccessibilityActivate{2})),
            "reentrant dispatch failed");
    require(!updates.view().tree, "callback disconnect failed");
}

} // namespace

int main() {
    test_transitions();
    test_bounds_and_reparent();
    test_reentrant_dispatch();
}
