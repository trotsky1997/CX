#pragma once

#include "document_tabs_state.hpp"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace cx::gpui {

class ElementTree;

// UI-thread-owned state for one workspace. Document IDs remain valid across
// close and reopen in that workspace. Element IDs are stable names supplied
// by the caller, never the entity IDs of a particular built tree.
class DocumentFocusRestore {
public:
    // Capture before selecting another tab or closing the active tab.
    // An empty focused ID clears the active document's remembered focus.
    bool remember(const DocumentTabsSnapshot& tabs, const ElementTree& tree);
    bool remember(const DocumentTabsSnapshot& tabs, std::string_view focused);

    [[nodiscard]] std::optional<std::string> remembered(DocumentId id) const;

    // Try the remembered ID, then the caller's fallback IDs in order. Only IDs
    // in valid_targets may be attempted. The tree enforces visibility,
    // focusability and its current focus scope. An unsuccessful restoration
    // leaves the tree blurred. An inactive or missing tab leaves it untouched.
    bool restore(const DocumentTabsSnapshot& tabs, ElementTree& tree,
                 std::span<const std::string_view> valid_targets) const;

    // The callback must return true only when it actually focused the ID.
    // This overload also supports callers that manage focus outside a tree.
    bool restore(const DocumentTabsSnapshot& tabs,
                 std::span<const std::string_view> valid_targets,
                 const std::function<bool(std::string_view)>& try_focus) const;

    // Closing a tab retains its entry for reopening. Use forget when the
    // document is permanently retired, or clear when replacing the workspace.
    void forget(DocumentId id);
    void clear() noexcept;

private:
    std::unordered_map<DocumentId, std::string> focused_;
};

} // namespace cx::gpui
