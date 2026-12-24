#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_set>
#include <vector>

namespace cx::gpui {

enum class SelectionChangeMode {
    Replace,
    Add,
    Remove,
    Extend
};

// The IDs are application-assigned and remain stable across changes to the
// displayed order. Returned selections are ordered by the supplied item list.
struct AccessibilitySelection {
    std::vector<std::uint64_t> selected_ids;
    std::optional<std::uint64_t> anchor_id;
};

// Returns nullopt when the ordered list contains duplicates, or when an ID in
// the current selection, anchor, or requested change is absent from that list.
// In single-select mode Add and Extend select only the requested item; Remove
// clears only when its requested item is currently selected.
[[nodiscard]] inline std::optional<AccessibilitySelection> apply_selection_change(
    std::span<const std::uint64_t> ordered_ids,
    std::span<const std::uint64_t> current_selected_ids,
    std::optional<std::uint64_t> current_anchor_id,
    SelectionChangeMode mode,
    std::optional<std::uint64_t> requested_id,
    bool multi_select) {
    std::unordered_set<std::uint64_t> known;
    known.reserve(ordered_ids.size());
    for (const auto id : ordered_ids) {
        if (!known.insert(id).second) return std::nullopt;
    }

    std::unordered_set<std::uint64_t> selected;
    selected.reserve(current_selected_ids.size());
    for (const auto id : current_selected_ids) {
        if (!known.contains(id) || !selected.insert(id).second) return std::nullopt;
    }
    if (current_anchor_id && !known.contains(*current_anchor_id)) return std::nullopt;
    if (requested_id && !known.contains(*requested_id)) return std::nullopt;

    AccessibilitySelection result;
    result.anchor_id = current_anchor_id;

    if (!requested_id) {
        // A missing target is valid only for clearing an existing selection.
        if (mode != SelectionChangeMode::Replace) return std::nullopt;
        selected.clear();
        if (selected.empty()) result.anchor_id.reset();
    } else if (!multi_select) {
        switch (mode) {
        case SelectionChangeMode::Replace:
        case SelectionChangeMode::Add:
        case SelectionChangeMode::Extend:
            selected.clear();
            selected.insert(*requested_id);
            result.anchor_id = *requested_id;
            break;
        case SelectionChangeMode::Remove:
            selected.erase(*requested_id);
            if (selected.empty()) result.anchor_id.reset();
            else if (!result.anchor_id || !selected.contains(*result.anchor_id))
                result.anchor_id = *std::find_if(ordered_ids.begin(), ordered_ids.end(), [&](auto id) { return selected.contains(id); });
            break;
        }
    } else {
        switch (mode) {
        case SelectionChangeMode::Replace:
            selected.clear();
            selected.insert(*requested_id);
            result.anchor_id = *requested_id;
            break;
        case SelectionChangeMode::Add:
            selected.insert(*requested_id);
            result.anchor_id = *requested_id;
            break;
        case SelectionChangeMode::Remove:
            selected.erase(*requested_id);
            if (selected.empty()) result.anchor_id.reset();
            else if (!result.anchor_id || !selected.contains(*result.anchor_id))
                result.anchor_id = *std::find_if(ordered_ids.begin(), ordered_ids.end(), [&](auto id) { return selected.contains(id); });
            break;
        case SelectionChangeMode::Extend: {
            const auto anchor = result.anchor_id && known.contains(*result.anchor_id)
                ? result.anchor_id : requested_id;
            const auto anchor_it = std::find(ordered_ids.begin(), ordered_ids.end(), *anchor);
            const auto target_it = std::find(ordered_ids.begin(), ordered_ids.end(), *requested_id);
            const auto anchor_index = static_cast<std::size_t>(anchor_it - ordered_ids.begin());
            const auto target_index = static_cast<std::size_t>(target_it - ordered_ids.begin());
            const auto first = std::min(anchor_index, target_index);
            const auto last = std::max(anchor_index, target_index);
            selected.clear();
            for (std::size_t i = first; i <= last; ++i) selected.insert(ordered_ids[i]);
            result.anchor_id = *anchor;
            break;
        }
        }
    }

    if (!multi_select && selected.size() > 1) {
        const auto retained = result.anchor_id && selected.contains(*result.anchor_id)
            ? *result.anchor_id : *std::find_if(ordered_ids.begin(), ordered_ids.end(), [&](auto id) { return selected.contains(id); });
        selected.clear();
        selected.insert(retained);
        result.anchor_id = retained;
    }
    result.selected_ids.reserve(selected.size());
    for (const auto id : ordered_ids) {
        if (selected.contains(id)) result.selected_ids.push_back(id);
    }
    if (result.selected_ids.empty()) result.anchor_id.reset();
    return result;
}

} // namespace cx::gpui
