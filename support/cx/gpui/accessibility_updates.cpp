#include "accessibility_updates.hpp"

#include <algorithm>
#include <limits>
#include <unordered_map>
#include <utility>

namespace cx::gpui {
namespace {

using Id = std::uint64_t;
using Property = AccessibilityProperty;

struct Entry {
    const AccessibilityNode* node{};
    std::size_t index{};
    std::vector<Id> children;
};

using Index = std::unordered_map<Id, Entry>;

Index index_tree(const AccessibilityTree& tree) {
    Index index;
    index.reserve(tree.size());
    for (const auto* node : tree.ordered()) {
        Entry entry;
        entry.node = node;
        const auto children = tree.children(node->id);
        entry.children.reserve(children.size());
        for (const auto* child : children) {
            entry.children.push_back(child->id);
        }
        index.emplace(node->id, std::move(entry));
    }
    for (const auto& item : index) {
        const auto& children = item.second.children;
        for (std::size_t i = 0; i < children.size(); ++i)
            index.at(children[i]).index = i;
    }
    return index;
}

Property differences(const Entry& before, const Entry& after) {
    const auto& a = *before.node;
    const auto& b = *after.node;
    Property result = Property::none;
    if (a.label != b.label) result = result | Property::name;
    if (a.value != b.value) result = result | Property::value;
    if (a.enabled != b.enabled || a.focused != b.focused ||
        a.checked != b.checked || a.selected != b.selected ||
        a.expanded != b.expanded)
        result = result | Property::state;
    if (a.role != b.role) result = result | Property::role;
    if (a.parent != b.parent) result = result | Property::parent;
    if (before.children != after.children) result = result | Property::children;
    return result;
}

Id focused_id(const AccessibilityTree* tree) noexcept {
    const auto* node = tree ? tree->focused() : nullptr;
    return node ? node->id : 0;
}

AccessibilityNodeChange change_for(const Entry& entry, AccessibilityChangeKind kind,
                                   Property properties = Property::none) {
    return {entry.node->id, kind, properties, entry.node->parent, entry.index};
}

} // namespace

AccessibilityUpdates::AccessibilityUpdates(std::size_t max_nodes) noexcept
    : max_nodes_(max_nodes) {}

AccessibilityView AccessibilityUpdates::view() const noexcept {
    return {tree_, revision_};
}

std::optional<AccessibilityUpdate> AccessibilityUpdates::replace(
    const AccessibilityTree& tree, AccessibilityActionCallback callback) {
    if (!tree.root() || tree.size() > max_nodes_ ||
        revision_ == std::numeric_limits<std::uint64_t>::max())
        return std::nullopt;

    // Construct everything before committing, including the owning snapshot.
    auto next = std::make_shared<const AccessibilityTree>(tree);
    const auto old_index = tree_ ? index_tree(*tree_) : Index{};
    const auto new_index = index_tree(*next);
    const bool same_root = tree_ && tree_->root()->id == next->root()->id;
    AccessibilityUpdate update;
    update.revision = revision_ + 1;
    update.locations_refreshed = true;
    update.nodes.reserve(old_index.size() + new_index.size());

    // Reverse preorder removes descendants before their ancestors.
    if (tree_) {
        const auto ordered = tree_->ordered();
        for (auto it = ordered.rbegin(); it != ordered.rend(); ++it) {
            const auto id = (*it)->id;
            if (!same_root || new_index.find(id) == new_index.end())
                update.nodes.push_back(change_for(old_index.at(id), AccessibilityChangeKind::removed));
        }
    }
    // Preorder adds ancestors before descendants. Updates include child order
    // changes, even when the child ID set is unchanged.
    for (const auto* node : next->ordered()) {
        const auto& entry = new_index.at(node->id);
        const auto old = old_index.find(node->id);
        if (!same_root || old == old_index.end()) {
            update.nodes.push_back(change_for(entry, AccessibilityChangeKind::added));
        } else {
            const auto properties = differences(old->second, entry);
            if (properties != Property::none)
                update.nodes.push_back(change_for(entry, AccessibilityChangeKind::updated, properties));
        }
    }

    const auto previous_focus = focused_id(tree_.get());
    const auto current_focus = focused_id(next.get());
    if (previous_focus != current_focus || (!same_root && previous_focus != 0))
        update.focus = AccessibilityFocusChange{previous_focus, current_focus};

    tree_ = std::move(next);
    callback_ = std::move(callback);
    revision_ = update.revision;
    return update;
}

AccessibilityActionResult AccessibilityUpdates::dispatch(
    std::uint64_t revision, const AccessibilityAction& action) const {
    const auto id = std::visit([](const auto& request) { return request.node_id; }, action);
    if (!tree_ || revision != revision_)
        return AccessibilityActionError{AccessibilityActionErrorCode::StaleSnapshot, id,
                                        "Accessibility snapshot is no longer current"};

    // A callback may replace or disconnect the snapshot during dispatch.
    // Keep both the tree and callable alive until dispatch completes.
    const auto tree = tree_;
    const auto callback = callback_;
    return dispatch_accessibility_action(*tree, action, callback);
}

void AccessibilityUpdates::disconnect() noexcept {
    tree_.reset();
    callback_ = {};
    // replace() always advances the revision, so reconnecting cannot revive
    // requests issued before disconnection.
}

} // namespace cx::gpui
