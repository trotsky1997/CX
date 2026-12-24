#include "accessibility_live_region.hpp"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace cx::gpui {
namespace {

LiveRegionState state_of(const AccessibilityNode& node) noexcept {
    return {node.enabled, node.focused, node.checked, node.selected, node.expanded};
}

bool state_changed(const AccessibilityNode& a, const AccessibilityNode& b) noexcept {
    return a.enabled != b.enabled || a.focused != b.focused ||
           a.checked != b.checked || a.selected != b.selected || a.expanded != b.expanded;
}

void append_part(std::string& text, const std::string& part) {
    if (part.empty()) return;
    if (!text.empty()) text += ", ";
    text += part;
}

std::string announcement_text(const AccessibilityNode& node, const AccessibilityNode* old,
                              AccessibilityProperty properties) {
    std::string text;
    if (has_property(properties, AccessibilityProperty::name)) append_part(text, node.label);
    if (has_property(properties, AccessibilityProperty::value)) append_part(text, node.value);
    if (old && has_property(properties, AccessibilityProperty::state)) {
        if (old->enabled != node.enabled) append_part(text, node.enabled ? "enabled" : "disabled");
        if (old->focused != node.focused) append_part(text, node.focused ? "focused" : "unfocused");
        if (old->checked != node.checked) append_part(text, node.checked ? "checked" : "unchecked");
        if (old->selected != node.selected) append_part(text, node.selected ? "selected" : "unselected");
        if (old->expanded != node.expanded) append_part(text, node.expanded ? "expanded" : "collapsed");
    }
    return text;
}

} // namespace

AccessibilityLiveRegionQueue::AccessibilityLiveRegionQueue(std::size_t capacity) noexcept
    : capacity_(capacity) {}

void AccessibilityLiveRegionQueue::update(
    const AccessibilityView& previous, const AccessibilityView& current,
    std::span<const AccessibilityLiveRegion> regions) {
    const auto* old_tree = previous.tree.get();
    const auto* new_tree = current.tree.get();
    if (!new_tree || !new_tree->root()) {
        clear();
        return;
    }
    if (old_tree && old_tree->root() && old_tree->root()->id != new_tree->root()->id) {
        clear();
        old_tree = nullptr;
    }

    std::unordered_map<std::uint64_t, LiveRegionPriority> priorities;
    priorities.reserve(regions.size());
    for (const auto& region : regions) priorities.emplace(region.node_id, region.priority);

    for (auto it = pending_.begin(); it != pending_.end();) {
        const auto policy = priorities.find(it->node_id);
        if (policy == priorities.end() || policy->second == LiveRegionPriority::off ||
            !new_tree->find(it->node_id)) {
            it = pending_.erase(it);
        } else {
            it->priority = policy->second;
            ++it;
        }
    }
    if (capacity_ == 0) return;

    // Tree order makes announcements deterministic even when policy order varies.
    for (const auto* node : new_tree->ordered()) {
        const auto policy = priorities.find(node->id);
        if (policy == priorities.end() || policy->second == LiveRegionPriority::off) continue;
        const auto* old = old_tree ? old_tree->find(node->id) : nullptr;
        auto properties = AccessibilityProperty::none;
        if ((!old && !node->label.empty()) || (old && old->label != node->label))
            properties = properties | AccessibilityProperty::name;
        if ((!old && !node->value.empty()) || (old && old->value != node->value))
            properties = properties | AccessibilityProperty::value;
        if (old && state_changed(*old, *node)) properties = properties | AccessibilityProperty::state;
        if (properties == AccessibilityProperty::none) continue;

        auto text = announcement_text(*node, old, properties);
        if (text.empty()) {
            // A cleared label or value still represents a change. Use remaining
            // identifying content when possible, and discard obsolete pending text.
            append_part(text, node->label);
            append_part(text, node->value);
            if (text.empty()) {
                std::erase_if(pending_, [node](const auto& event) { return event.node_id == node->id; });
                continue;
            }
        }
        enqueue({node->id, policy->second, properties, node->label, node->value,
                 state_of(*node), std::move(text)});
    }
}

void AccessibilityLiveRegionQueue::enqueue(LiveRegionAnnouncement announcement) {
    const auto existing = std::find_if(pending_.begin(), pending_.end(),
        [&announcement](const auto& event) { return event.node_id == announcement.node_id; });
    if (existing != pending_.end()) {
        announcement.properties = announcement.properties | existing->properties;
        // Preserve assertiveness already requested for this pending event.
        if (existing->priority == LiveRegionPriority::assertive)
            announcement.priority = LiveRegionPriority::assertive;
        *existing = std::move(announcement);
        return;
    }
    if (pending_.size() == capacity_) {
        const auto polite = std::find_if(pending_.begin(), pending_.end(), [](const auto& event) {
            return event.priority == LiveRegionPriority::polite;
        });
        if (polite != pending_.end()) {
            pending_.erase(polite);
        } else if (announcement.priority == LiveRegionPriority::assertive) {
            pending_.pop_front();
        } else {
            return;
        }
    }
    pending_.push_back(std::move(announcement));
}

bool AccessibilityLiveRegionQueue::pop(LiveRegionAnnouncement& announcement) {
    if (pending_.empty()) return false;
    announcement = std::move(pending_.front());
    pending_.pop_front();
    return true;
}

std::size_t AccessibilityLiveRegionQueue::size() const noexcept { return pending_.size(); }
std::size_t AccessibilityLiveRegionQueue::capacity() const noexcept { return capacity_; }
void AccessibilityLiveRegionQueue::clear() noexcept { pending_.clear(); }

} // namespace cx::gpui
