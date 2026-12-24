#pragma once

#include "accessibility.hpp"
#include "accessibility_selection.hpp"
#include "input.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <variant>

namespace cx::gpui {

struct AccessibilityActivate {
    std::uint64_t node_id{};
};

struct AccessibilityFocus {
    std::uint64_t node_id{};
};

struct AccessibilityValueChange {
    std::uint64_t node_id{};
    std::string value;
};

struct AccessibilitySelectionChange {
    std::uint64_t node_id{};
    SelectionChangeMode mode = SelectionChangeMode::Replace;
};

using AccessibilityAction = std::variant<AccessibilityActivate,
                                         AccessibilityFocus,
                                         AccessibilityValueChange,
                                         AccessibilitySelectionChange>;

enum class AccessibilityActionErrorCode {
    MissingNode,
    DisabledNode,
    UnsupportedRole,
    CallbackRejected,
    StaleSnapshot
};

struct AccessibilityActionError {
    AccessibilityActionErrorCode code{};
    std::uint64_t node_id{};
    std::string message;
};

using AccessibilityActionResult = std::variant<std::monostate, AccessibilityActionError>;
using AccessibilityActionCallback =
    std::function<bool(const AccessibilityNode&, const AccessibilityAction&)>;

// Dispatches against the caller's current application tree. The callback owns
// application-specific state changes; the tree remains a read-only snapshot.
[[nodiscard]] inline AccessibilityActionResult dispatch_accessibility_action(
    const AccessibilityTree& tree,
    const AccessibilityAction& action,
    const AccessibilityActionCallback& callback) {
    const auto node_id = std::visit([](const auto& request) { return request.node_id; }, action);
    const auto* node = tree.find(node_id);
    if (!node)
        return AccessibilityActionError{AccessibilityActionErrorCode::MissingNode, node_id,
                                        "Accessibility node does not exist in this tree"};

    if (!node->enabled)
        return AccessibilityActionError{AccessibilityActionErrorCode::DisabledNode, node_id,
                                        "Accessibility node is disabled"};

    const bool supported = std::visit([node](const auto& request) {
        using Request = std::decay_t<decltype(request)>;
        if constexpr (std::is_same_v<Request, AccessibilityFocus>) {
            return node->role != AccessibilityRole::Label && node->role != AccessibilityRole::Image;
        } else if constexpr (std::is_same_v<Request, AccessibilitySelectionChange>) {
            return node->role == AccessibilityRole::Option || node->role == AccessibilityRole::Row ||
                   node->role == AccessibilityRole::Tab || node->role == AccessibilityRole::MenuItem ||
                   node->role == AccessibilityRole::RadioButton;
        } else if constexpr (std::is_same_v<Request, AccessibilityValueChange>) {
            return node->role == AccessibilityRole::TextInput ||
                   node->role == AccessibilityRole::Checkbox ||
                   node->role == AccessibilityRole::Slider ||
                   node->role == AccessibilityRole::Splitter;
        } else {
            return node->role == AccessibilityRole::Button ||
                   node->role == AccessibilityRole::RadioButton ||
                   node->role == AccessibilityRole::MenuItem ||
                   node->role == AccessibilityRole::Checkbox ||
                   node->role == AccessibilityRole::Tab ||
                   node->role == AccessibilityRole::Row ||
                   node->role == AccessibilityRole::ColumnHeader ||
                   node->role == AccessibilityRole::Splitter ||
                   node->role == AccessibilityRole::ComboBox ||
                   node->role == AccessibilityRole::Option;
        }
    }, action);
    if (!supported)
        return AccessibilityActionError{AccessibilityActionErrorCode::UnsupportedRole, node_id,
                                        "Action is not supported by this accessibility role"};
    if (!callback || !callback(*node, action))
        return AccessibilityActionError{AccessibilityActionErrorCode::CallbackRejected, node_id,
                                        "Application callback rejected the accessibility action"};
    return std::monostate{};
}

// Keyboard activation and accessibility activation use the same action request
// and dispatch path. Non-activation keys are left to the caller's key handling.
[[nodiscard]] inline AccessibilityActionResult dispatch_accessibility_key(
    const AccessibilityTree& tree,
    std::uint64_t node_id,
    const KeyEvent& event,
    const AccessibilityActionCallback& callback) {
    if (!event.pressed || (event.key != Key::enter && event.key != Key::space))
        return AccessibilityActionError{AccessibilityActionErrorCode::UnsupportedRole, node_id,
                                        "Key event is not an activation request"};
    return dispatch_accessibility_action(tree, AccessibilityActivate{node_id}, callback);
}

} // namespace cx::gpui
