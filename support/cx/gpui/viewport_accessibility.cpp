#include "viewport_accessibility.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace cx::gpui {
namespace {

bool valid_viewport(Rect r) {
    return std::isfinite(r.x) && std::isfinite(r.y) &&
           std::isfinite(r.width) && std::isfinite(r.height) &&
           r.width > 0 && r.height > 0;
}

Rect row_bounds(Rect viewport, float top, float bottom, float offset,
                float model_height) {
    if (!valid_viewport(viewport) || model_height <= 0) return {};
    const float height = std::min(viewport.height, model_height);
    const float start = std::clamp(top - offset, 0.0F, height);
    const float end = std::clamp(bottom - offset, 0.0F, height);
    if (end <= start) return {};
    return {viewport.x, viewport.y + start, viewport.width, end - start};
}

template<class Model, class Lookup>
std::vector<AccessibilityNode> project(
    const Model& model, std::size_t count, std::size_t first, std::size_t last,
    Rect viewport, std::uint64_t parent, const Lookup& lookup,
    std::optional<std::size_t> focused, std::optional<std::size_t> selected,
    bool enabled) {
    if (!parent) throw std::invalid_argument("list parent ID must be nonzero");
    if (focused && *focused >= count) focused.reset();
    if (selected && *selected >= count) selected.reset();

    std::vector<std::size_t> indices;
    if (valid_viewport(viewport) && model.viewport_height() > 0) {
        for (std::size_t i = first; i < last; ++i) {
            const auto bounds = row_bounds(viewport, model.row_top(i), model.row_bottom(i),
                                           model.scroll_offset(), model.viewport_height());
            if (bounds.width > 0 && bounds.height > 0) indices.push_back(i);
        }
    }
    if (focused) indices.push_back(*focused);
    if (selected) indices.push_back(*selected);
    std::sort(indices.begin(), indices.end());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());

    std::unordered_set<std::uint64_t> ids{parent};
    std::vector<AccessibilityNode> nodes;
    nodes.reserve(indices.size());
    for (const auto i : indices) {
        auto item = lookup(i);
        if (!item.id || !ids.insert(item.id).second)
            throw std::invalid_argument("list item IDs must be nonzero and unique");
        AccessibilityNode node;
        node.id = item.id;
        node.parent = parent;
        node.role = AccessibilityRole::Option;
        node.bounds = row_bounds(viewport, model.row_top(i), model.row_bottom(i),
                                 model.scroll_offset(), model.viewport_height());
        node.label = std::move(item.label);
        node.enabled = enabled && item.enabled;
        node.focused = node.enabled && focused && *focused == i;
        node.selected = selected && *selected == i;
        nodes.push_back(std::move(node));
    }
    return nodes;
}

} // namespace

std::vector<AccessibilityNode> project_viewport_accessibility(
    const VirtualListModel& model, Rect viewport, std::uint64_t parent,
    const ViewportItemLookup& lookup, ViewportListAccessibilityState state) {
    if (!lookup) throw std::invalid_argument("list item lookup is required");
    const auto range = model.visible_range();
    return project(model, model.item_count(), range.first, range.last, viewport,
                   parent, lookup, state.focused_index, state.selected_index, state.enabled);
}

std::vector<AccessibilityNode> project_viewport_accessibility(
    const VariableRowListModel& model, Rect viewport, std::uint64_t parent,
    std::optional<std::uint64_t> focused_id, const ViewportItemLookup& lookup,
    bool enabled) {
    const auto range = model.visible_range();
    const auto focused = focused_id ? model.index_of(*focused_id) : std::nullopt;
    const auto selected = model.selected_id() ? model.index_of(*model.selected_id()) : std::nullopt;
    const auto item = [&](std::size_t i) {
        auto info = lookup ? lookup(i) : ViewportItemAccessibility{};
        info.id = model.rows()[i].id;
        return info;
    };
    return project(model, model.rows().size(), range.first, range.last, viewport,
                   parent, item, focused, selected, enabled);
}

} // namespace cx::gpui
