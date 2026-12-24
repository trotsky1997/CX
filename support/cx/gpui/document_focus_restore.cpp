#include "document_focus_restore.hpp"
#include "element_tree.hpp"

#include <algorithm>

namespace cx::gpui {
namespace {

bool has_active_tab(const DocumentTabsSnapshot& tabs) {
    return tabs.active != 0 && std::any_of(tabs.tabs.begin(), tabs.tabs.end(),
        [&tabs](const DocumentTab& tab) { return tab.id == tabs.active; });
}

} // namespace

bool DocumentFocusRestore::remember(const DocumentTabsSnapshot& tabs,
                                    const ElementTree& tree) {
    return remember(tabs, tree.focused_id());
}

bool DocumentFocusRestore::remember(const DocumentTabsSnapshot& tabs,
                                    std::string_view focused) {
    if (!has_active_tab(tabs)) return false;
    if (focused.empty()) {
        focused_.erase(tabs.active);
    } else {
        focused_[tabs.active] = std::string(focused);
    }
    return true;
}

std::optional<std::string> DocumentFocusRestore::remembered(DocumentId id) const {
    const auto found = focused_.find(id);
    if (found == focused_.end()) return std::nullopt;
    return found->second;
}

bool DocumentFocusRestore::restore(const DocumentTabsSnapshot& tabs, ElementTree& tree,
                                   std::span<const std::string_view> valid_targets) const {
    if (!has_active_tab(tabs)) return false;
    tree.blur();
    return restore(tabs, valid_targets, [&tree](std::string_view id) {
        return tree.focus(id);
    });
}

bool DocumentFocusRestore::restore(
    const DocumentTabsSnapshot& tabs,
    std::span<const std::string_view> valid_targets,
    const std::function<bool(std::string_view)>& try_focus) const {
    if (!has_active_tab(tabs) || !try_focus) return false;

    const auto saved = focused_.find(tabs.active);
    const bool has_saved = saved != focused_.end() &&
        std::find(valid_targets.begin(), valid_targets.end(),
                  std::string_view(saved->second)) != valid_targets.end();
    if (has_saved && try_focus(saved->second)) return true;

    for (auto target = valid_targets.begin(); target != valid_targets.end(); ++target) {
        if (target->empty() || (has_saved && *target == saved->second)) continue;
        // Avoid retrying duplicate caller entries after a failed focus.
        if (std::find(valid_targets.begin(), target, *target) != target) continue;
        if (try_focus(*target)) return true;
    }
    return false;
}

void DocumentFocusRestore::forget(DocumentId id) {
    focused_.erase(id);
}

void DocumentFocusRestore::clear() noexcept {
    focused_.clear();
}

} // namespace cx::gpui
