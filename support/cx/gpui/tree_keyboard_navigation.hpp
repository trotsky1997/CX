#pragma once

#include "tree_model.hpp"

#include <optional>

namespace cx::gpui {

// The focused row is the model selection while the tree owns keyboard focus.
struct TreeKeyboardFocus {
    bool tree_focused{};
    std::optional<TreeNodeId> row;
};

struct TreeKeyboardResult {
    bool handled{};
    bool selection_changed{};
    bool expansion_changed{};
    TreeKeyboardFocus accessibility_focus;
};

// UI-thread controller. The caller owns the model and must keep it alive.
class TreeKeyboardNavigation {
public:
    explicit TreeKeyboardNavigation(TreeModel& model) noexcept : model_(model) {}

    // Focus changes do not select a row implicitly.
    [[nodiscard]] TreeKeyboardFocus set_focused(bool focused);
    [[nodiscard]] TreeKeyboardFocus accessibility_focus() const;

    // Synchronize after external model changes. Preserve the selected ID when
    // visible. If removed, select the nearest surviving visible row by index.
    [[nodiscard]] TreeKeyboardFocus synchronize();

    [[nodiscard]] TreeKeyboardResult navigate(TreeNavigation command);

private:
    [[nodiscard]] std::optional<std::size_t> selected_index(
        const std::vector<TreeRow>& rows) const;
    void remember_selection();

    TreeModel& model_;
    bool focused_{};
    std::optional<TreeNodeId> last_selected_;
    std::optional<std::size_t> last_index_;
};

} // namespace cx::gpui
