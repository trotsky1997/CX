#pragma once

#include "accessibility_actions.hpp"

#include <cstdint>
#include <memory>
#include <utility>

namespace cx::gpui {

// MSAA constants, kept portable for source-level mapping checks.
[[nodiscard]] constexpr long msaa_role(AccessibilityRole role) noexcept {
    switch (role) {
    case AccessibilityRole::Window: return 0x09;
    case AccessibilityRole::Group: return 0x14;
    case AccessibilityRole::Label: return 0x29;
    case AccessibilityRole::Button: return 0x2b;
    case AccessibilityRole::TextInput: return 0x2a;
    case AccessibilityRole::Checkbox: return 0x2c;
    case AccessibilityRole::Slider: return 0x33;
    case AccessibilityRole::Image: return 0x28;
    case AccessibilityRole::TabList: return 0x3c;
    case AccessibilityRole::Tab: return 0x25;
    case AccessibilityRole::TabPanel: return 0x26;
    case AccessibilityRole::Table: return 0x18;
    case AccessibilityRole::Row: return 0x1c;
    case AccessibilityRole::ColumnHeader: return 0x19;
    case AccessibilityRole::Cell: return 0x1d;
    case AccessibilityRole::Splitter: return 0x15;
    case AccessibilityRole::ComboBox: return 0x2e;
    case AccessibilityRole::ListBox: return 0x21;
    case AccessibilityRole::Option: return 0x22;
    case AccessibilityRole::ProgressBar: return 0x30;
    case AccessibilityRole::RadioButton: return 0x2d;
    case AccessibilityRole::MenuBar: return 0x02;
    case AccessibilityRole::Menu: return 0x0b;
    case AccessibilityRole::MenuItem: return 0x0c;
    case AccessibilityRole::Separator: return 0x15;
    }
    return 0x0a;
}

[[nodiscard]] constexpr long msaa_state(const AccessibilityNode& node) noexcept {
    constexpr long unavailable = 0x00000001;
    constexpr long focused = 0x00000004;
    constexpr long selected = 0x00000002;
    constexpr long checked = 0x00000010;
    constexpr long focusable = 0x00100000;
    constexpr long selectable = 0x00200000;
    constexpr long expanded = 0x00000200;
    constexpr long collapsed = 0x00000400;
    return (!node.enabled ? unavailable : 0) |
           (node.enabled && node.focused ? focused : 0) |
           ((node.role == AccessibilityRole::Checkbox || node.role == AccessibilityRole::RadioButton ||
             node.role == AccessibilityRole::MenuItem) && node.checked ? checked : 0) |
           ((node.role == AccessibilityRole::Tab || node.role == AccessibilityRole::Row ||
             node.role == AccessibilityRole::Option || node.role == AccessibilityRole::MenuItem) && node.selected ? selected : 0) |
           (node.role == AccessibilityRole::Tab || node.role == AccessibilityRole::Row ||
            node.role == AccessibilityRole::Option || node.role == AccessibilityRole::MenuItem ? selectable : 0) |
           (node.role == AccessibilityRole::ComboBox ? (node.expanded?expanded:collapsed) : 0) |
           (node.role == AccessibilityRole::MenuItem && node.expanded ? expanded : 0) |
           (node.enabled && node.role != AccessibilityRole::Label &&
            node.role != AccessibilityRole::Image && node.role != AccessibilityRole::TabList &&
            node.role != AccessibilityRole::TabPanel && node.role != AccessibilityRole::Cell &&
            node.role != AccessibilityRole::ProgressBar && node.role != AccessibilityRole::Separator ? focusable : 0);
}

// Owns a copy of the tree. All operations, including destruction, belong to
// the creating UI thread. Disconnect before releasing application callback data.
class AccessibilitySnapshot {
public:
    AccessibilitySnapshot(const AccessibilityTree& tree, AccessibilityActionCallback callback)
        : tree_(std::make_shared<const AccessibilityTree>(tree)), callback_(std::move(callback)) {}
    AccessibilitySnapshot(const AccessibilitySnapshot&) = delete;
    AccessibilitySnapshot& operator=(const AccessibilitySnapshot&) = delete;

    [[nodiscard]] const AccessibilityTree* tree() const noexcept { return tree_.get(); }
    // Refresh an active native root while preserving its stable identity.
    bool replace(const AccessibilityTree& tree,AccessibilityActionCallback callback) {
        if(!tree_ || !tree_->root() || !tree.root() || tree_->root()->id!=tree.root()->id) return false;
        auto candidate=std::make_shared<const AccessibilityTree>(tree);
        tree_=std::move(candidate); callback_=std::move(callback); return true;
    }
    [[nodiscard]] bool dispatch(const AccessibilityAction& action) const {
        // The callback may disconnect the adapter while dispatch is in progress.
        const auto tree = tree_;
        const auto callback = callback_;
        return tree && std::holds_alternative<std::monostate>(
            dispatch_accessibility_action(*tree, action, callback));
    }
    void disconnect() noexcept {
        tree_.reset();
        callback_ = {};
    }
private:
    std::shared_ptr<const AccessibilityTree> tree_;
    AccessibilityActionCallback callback_;
};

#ifdef _WIN32
// Attach only to the application's own HWND on its creating UI thread.
// Bounds are logical client pixels. scale is physical pixels per logical pixel.
// The host must disconnect before destroying the HWND or reusing its handle.
class WinAccessibility {
public:
    WinAccessibility();
    ~WinAccessibility();
    WinAccessibility(const WinAccessibility&) = delete;
    WinAccessibility& operator=(const WinAccessibility&) = delete;

    // Repeated calls refresh the same HWND/root on its UI owner thread.
    [[nodiscard]] bool connect(std::uintptr_t hwnd, const AccessibilityTree& tree,
                               AccessibilityActionCallback callback, double scale = 1.0);
    void disconnect() noexcept;
    // Call from the owning WndProc for WM_GETOBJECT. Return the result when true.
    [[nodiscard]] bool get_object(std::uintptr_t hwnd, std::uintptr_t wparam,
                                  std::intptr_t lparam, std::intptr_t& result) const noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
#endif

} // namespace cx::gpui
