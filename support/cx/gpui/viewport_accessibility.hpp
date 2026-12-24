#pragma once

#include "accessibility.hpp"
#include "virtual_list.hpp"
#include "variable_row_list.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace cx::gpui {

struct ViewportItemAccessibility {
    // Application-assigned accessibility ID, stable across scrolling and reorder.
    std::uint64_t id{};
    std::string label;
    bool enabled = true;
};

using ViewportItemLookup =
    std::function<ViewportItemAccessibility(std::size_t index)>;

struct ViewportListAccessibilityState {
    std::optional<std::size_t> focused_index;
    std::optional<std::size_t> selected_index;
    bool enabled = true;
};

// Produces Option children of an existing ListBox node. Bounds are in the
// same coordinate space as viewport. Only intersecting rows are projected,
// along with any offscreen focused or selected row. Offscreen rows have empty
// bounds. The caller owns the parent node and supplies globally unique IDs.
// Invalid parent IDs, duplicate projected IDs and invalid lookups throw.
[[nodiscard]] std::vector<AccessibilityNode> project_viewport_accessibility(
    const VirtualListModel& model, Rect viewport, std::uint64_t parent,
    const ViewportItemLookup& lookup,
    ViewportListAccessibilityState state = {});

// Uses the model's stable row IDs and selection. The label lookup is optional
// and supplies presentation metadata only; its ID is ignored. Focus is an
// independent stable row ID and survives reordering while the row exists.
[[nodiscard]] std::vector<AccessibilityNode> project_viewport_accessibility(
    const VariableRowListModel& model, Rect viewport, std::uint64_t parent,
    std::optional<std::uint64_t> focused_id = {},
    const ViewportItemLookup& lookup = {}, bool enabled = true);

} // namespace cx::gpui
