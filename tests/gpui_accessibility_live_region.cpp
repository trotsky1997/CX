#include "../support/cx/gpui/accessibility_live_region.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <utility>
#include <vector>

using namespace cx::gpui;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::abort();
    }
}

AccessibilityNode make_node(std::uint64_t id, std::uint64_t parent,
                            AccessibilityRole role, const char* label) {
    AccessibilityNode node;
    node.id = id;
    node.parent = parent;
    node.role = role;
    node.label = label;
    return node;
}

AccessibilityView snapshot(const std::vector<AccessibilityNode>& nodes, std::uint64_t revision) {
    auto tree = std::make_shared<AccessibilityTree>();
    require(tree->replace(nodes), "invalid test tree");
    return {std::move(tree), revision};
}

void test_changes() {
    auto root = make_node(1, 0, AccessibilityRole::Window, "Window");
    auto status = make_node(2, 1, AccessibilityRole::Label, "Status");
    auto other = make_node(3, 1, AccessibilityRole::Checkbox, "Choice");
    std::array regions{AccessibilityLiveRegion{2, LiveRegionPriority::polite},
                       AccessibilityLiveRegion{3, LiveRegionPriority::assertive}};
    AccessibilityLiveRegionQueue queue;
    auto first = snapshot({root, status, other}, 1);
    queue.update({}, first, regions);
    LiveRegionAnnouncement event;
    require(queue.pop(event) && event.node_id == 2 && event.text == "Status" &&
            event.priority == LiveRegionPriority::polite, "initial region missing");
    require(queue.pop(event) && event.node_id == 3 && event.priority == LiveRegionPriority::assertive,
            "assertive region missing");
    require(!queue.pop(event), "unexpected event");

    status.label = "Progress";
    status.value = "50%";
    other.checked = true;
    auto second = snapshot({root, other, status}, 2);
    queue.update(first, second, regions);
    require(queue.pop(event) && event.node_id == 3 && event.text == "checked" &&
            has_property(event.properties, AccessibilityProperty::state) && event.state.checked,
            "state change missing");
    require(queue.pop(event) && event.node_id == 2 && event.label == "Progress" &&
            event.value == "50%" && event.text == "Progress, 50%" &&
            has_property(event.properties, AccessibilityProperty::name) &&
            has_property(event.properties, AccessibilityProperty::value), "content change missing");
    queue.update(second, second, regions);
    require(queue.size() == 0, "unchanged snapshot announced");

    other.checked = false;
    other.selected = true;
    other.expanded = true;
    other.enabled = false;
    auto third = snapshot({root, status, other}, 3);
    queue.update(second, third, regions);
    require(queue.pop(event) && event.node_id == 3 && event.text == "disabled, unchecked, selected, expanded" &&
            !event.state.enabled && event.state.selected && event.state.expanded, "status text incorrect");
}

void test_bounds_and_coalescing() {
    auto root = make_node(1, 0, AccessibilityRole::Window, "Window");
    auto a = make_node(2, 1, AccessibilityRole::Label, "A");
    auto b = make_node(3, 1, AccessibilityRole::Label, "B");
    auto c = make_node(4, 1, AccessibilityRole::Label, "C");
    std::array regions{AccessibilityLiveRegion{2, LiveRegionPriority::polite},
                       AccessibilityLiveRegion{3, LiveRegionPriority::assertive},
                       AccessibilityLiveRegion{4, LiveRegionPriority::polite}};
    AccessibilityLiveRegionQueue queue(2);
    auto first = snapshot({root, a, b}, 1);
    queue.update({}, first, regions);
    a.value = "1";
    auto second = snapshot({root, a, b, c}, 2);
    queue.update(first, second, regions);
    require(queue.size() == 2 && queue.capacity() == 2, "queue bound violated");
    LiveRegionAnnouncement event;
    require(queue.pop(event) && event.node_id == 3, "assertive event lost to overflow");
    require(queue.pop(event) && event.node_id == 4, "new polite event missing");

    a.value = "2";
    auto third = snapshot({root, a, b, c}, 3);
    queue.update(second, third, regions);
    a.label = "Updated";
    auto fourth = snapshot({root, a, b, c}, 4);
    queue.update(third, fourth, regions);
    require(queue.size() == 1 && queue.pop(event) && event.node_id == 2 &&
            event.label == "Updated" && event.value == "2" &&
            has_property(event.properties, AccessibilityProperty::name) &&
            has_property(event.properties, AccessibilityProperty::value), "coalescing failed");

    AccessibilityLiveRegionQueue disabled(0);
    disabled.update({}, first, regions);
    require(disabled.size() == 0, "zero capacity accepted event");
}

void test_lifecycle() {
    auto root = make_node(1, 0, AccessibilityRole::Window, "Window");
    auto child = make_node(2, 1, AccessibilityRole::Label, "Message");
    std::array regions{AccessibilityLiveRegion{2, LiveRegionPriority::polite}};
    AccessibilityLiveRegionQueue queue(2);
    auto first = snapshot({root, child}, 1);
    queue.update({}, first, regions);
    auto removed = snapshot({root}, 2);
    queue.update(first, removed, regions);
    require(queue.size() == 0, "removed event retained");
    queue.update(removed, first, regions);
    require(queue.size() == 1, "added event missing");
    regions[0].priority = LiveRegionPriority::off;
    queue.update(first, first, regions);
    require(queue.size() == 0, "disabled region retained");
    regions[0].priority = LiveRegionPriority::polite;
    queue.update({}, first, regions);
    root.id = 10;
    child.parent = 10;
    auto replacement = snapshot({root, child}, 3);
    queue.update(first, replacement, regions);
    LiveRegionAnnouncement event;
    require(queue.pop(event) && event.node_id == 2 && event.text == "Message", "root replacement missing");
    queue.update({}, replacement, regions);
    queue.update(replacement, {}, regions);
    require(queue.size() == 0, "disconnect retained events");
}

} // namespace

int main() {
    test_changes();
    test_bounds_and_coalescing();
    test_lifecycle();
}
