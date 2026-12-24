#pragma once

#include "accessibility_actions.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace cx::gpui {

// Changes describe one committed transition. IDs refer to the new tree except
// for removed nodes, whose parent and position refer to the previous tree.
enum class AccessibilityChangeKind { added, removed, updated };

enum class AccessibilityProperty : std::uint32_t {
    none = 0,
    name = 1u << 0,
    value = 1u << 1,
    state = 1u << 2,
    children = 1u << 3,
    role = 1u << 4,
    parent = 1u << 5
};

[[nodiscard]] constexpr AccessibilityProperty operator|(
    AccessibilityProperty a, AccessibilityProperty b) noexcept {
    return static_cast<AccessibilityProperty>(static_cast<std::uint32_t>(a) |
                                              static_cast<std::uint32_t>(b));
}

[[nodiscard]] constexpr bool has_property(
    AccessibilityProperty properties, AccessibilityProperty property) noexcept {
    const auto mask = static_cast<std::uint32_t>(property);
    return (static_cast<std::uint32_t>(properties) & mask) == mask;
}

struct AccessibilityNodeChange {
    std::uint64_t node_id{};
    AccessibilityChangeKind kind{};
    AccessibilityProperty properties{AccessibilityProperty::none};
    std::uint64_t parent_id{};
    std::size_t index_in_parent{};
};

struct AccessibilityFocusChange {
    std::uint64_t previous{}; // Zero means no focus.
    std::uint64_t current{};
};

struct AccessibilityUpdate {
    std::uint64_t revision{};
    std::vector<AccessibilityNodeChange> nodes;
    std::optional<AccessibilityFocusChange> focus;
    // Geometry is refreshed with every committed tree, including geometry-only
    // transitions. Native adapters may use this flag to invalidate locations.
    bool locations_refreshed{};
};

// An owning, immutable view. Keeping a view alive also keeps its node pointers
// alive. A revision identifies the snapshot within its owning updates object.
struct AccessibilityView {
    std::shared_ptr<const AccessibilityTree> tree;
    std::uint64_t revision{};
};

// UI-thread confined. IDs must identify the same logical object across trees.
// The node limit bounds transition storage and work. Oversized updates leave
// the previous snapshot and callback unchanged.
class AccessibilityUpdates {
public:
    explicit AccessibilityUpdates(std::size_t max_nodes = 4096) noexcept;
    AccessibilityUpdates(const AccessibilityUpdates&) = delete;
    AccessibilityUpdates& operator=(const AccessibilityUpdates&) = delete;

    [[nodiscard]] AccessibilityView view() const noexcept;

    // Returns nullopt for an empty tree, an oversized tree or exhausted revision
    // space. The supplied tree must already have passed AccessibilityTree::replace.
    // A changed root is represented as removal and insertion of the whole tree.
    [[nodiscard]] std::optional<AccessibilityUpdate> replace(
        const AccessibilityTree& tree, AccessibilityActionCallback callback);

    // Native requests must carry the revision of the view that produced them.
    // A request from an older view is rejected even if its ID still exists.
    [[nodiscard]] AccessibilityActionResult dispatch(
        std::uint64_t revision, const AccessibilityAction& action) const;

    // Invalidates outstanding requests and releases the application callback.
    void disconnect() noexcept;

private:
    std::size_t max_nodes_;
    std::uint64_t revision_{};
    std::shared_ptr<const AccessibilityTree> tree_;
    AccessibilityActionCallback callback_;
};

} // namespace cx::gpui
