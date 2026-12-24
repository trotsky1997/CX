#pragma once

#include "geometry.hpp"
#include "scene.hpp"
#include "tree_model.hpp"
#include "virtual_list.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cx::gpui {

struct TreeViewStyle {
    float row_height{24.0F};
    float indent{16.0F};
    float twisty_width{16.0F};
    float text_size{14.0F};
    Color background{255, 255, 255, 255};
    Color foreground{32, 32, 32, 255};
    Color selected_background{55, 112, 200, 255};
    Color selected_foreground{255, 255, 255, 255};
    Color focus_border{32, 96, 180, 255};
    Color twisty{80, 80, 80, 255};
};

struct TreeItemSnapshot {
    TreeNodeId id{};
    std::size_t depth{};
    std::string label;
    bool expanded{};
    bool has_children{};
    bool selected{};
    bool focused{};
    bool visible{};
};

// Scene-rendered adapter over a caller-owned TreeModel. The adapter stores only
// viewport, focus, and style state; all nodes and expansion state live in model.
class TreeView {
public:
    explicit TreeView(TreeModel& model, TreeViewStyle style = {}) noexcept
        : model_(&model), style_(style) {}

    void set_bounds(Rect bounds) noexcept {
        bounds_ = bounds;
        normalize();
        update_viewport();
        scroll_to_selection();
    }
    [[nodiscard]] Rect bounds() const noexcept { return bounds_; }

    void set_style(TreeViewStyle style) noexcept {
        style_ = style;
        normalize();
        update_viewport();
        scroll_to_selection();
    }
    [[nodiscard]] const TreeViewStyle& style() const noexcept { return style_; }

    [[nodiscard]] bool focused() const noexcept { return focused_; }
    void focus() noexcept { focused_ = true; }
    void blur() noexcept { focused_ = false; }

    [[nodiscard]] float scroll_offset() const noexcept { return list_.scroll_offset(); }
    void set_scroll_offset(float offset) noexcept { list_.set_scroll_offset(offset); }
    void scroll_by(float delta) noexcept { list_.set_scroll_offset(list_.scroll_offset() + delta); }

    // Refresh the viewport only after a successful model move.
    [[nodiscard]] bool move_subtree(TreeNodeId id, TreeNodeId parent, std::size_t position) {
        if (!model_->move_subtree(id, parent, position)) return false;
        update_viewport();
        scroll_to_selection();
        return true;
    }

    // Row hit testing uses the current visible traversal, so collapsed nodes
    // cannot be selected through stale screen coordinates.
    [[nodiscard]] std::optional<TreeNodeId> hit_test(Point point) const {
        if (!bounds_.contains(point.x, point.y) || style_.row_height <= 0.0F) return std::nullopt;
        const auto rows = model_->visible_rows();
        const float local_y = point.y - bounds_.y + list_.scroll_offset();
        const auto index = static_cast<std::size_t>(local_y / style_.row_height);
        if (index >= rows.size()) return std::nullopt;
        return rows[index].id;
    }

    // Left click selects a row; clicking its twisty toggles expansion instead.
    [[nodiscard]] bool pointer_down(Point point) {
        const auto id = hit_test(point);
        if (!id) return false;
        focused_ = true;
        const auto rows = model_->visible_rows();
        const auto it = std::find_if(rows.begin(), rows.end(), [id](const TreeRow& row) { return row.id == *id; });
        if (it == rows.end()) return false;
        const float row_top = bounds_.y + static_cast<float>(it - rows.begin()) * style_.row_height - list_.scroll_offset();
        const float twisty_left = bounds_.x + static_cast<float>(it->depth) * style_.indent;
        const float twisty_right = twisty_left + style_.twisty_width;
        if (it->has_children && point.x >= twisty_left && point.x < twisty_right) {
            const bool changed = model_->set_expanded(it->id, !it->expanded);
            update_viewport();
            scroll_to_selection();
            return changed;
        }
        const bool changed = model_->select(*id);
        if (changed) ensure_row_visible(static_cast<std::size_t>(it - rows.begin()));
        return changed;
    }

    // Handles pressed navigation keys only. Successful model navigation keeps
    // the selected row inside the viewport.
    [[nodiscard]] bool key_down(Key key, bool pressed = true) {
        if (!pressed) return false;
        TreeNavigation command;
        switch (key) {
        case Key::up: command = TreeNavigation::up; break;
        case Key::down: command = TreeNavigation::down; break;
        case Key::home: command = TreeNavigation::home; break;
        case Key::end: command = TreeNavigation::end; break;
        case Key::left: command = TreeNavigation::left; break;
        case Key::right: command = TreeNavigation::right; break;
        default: return false;
        }
        const bool changed = model_->navigate(command);
        if (changed) {
            update_viewport();
            scroll_to_selection();
        }
        return changed;
    }

    [[nodiscard]] std::vector<TreeItemSnapshot> accessibility_snapshot() const {
        const auto rows = model_->visible_rows();
        const auto selection = model_->selection();
        std::vector<TreeItemSnapshot> result;
        result.reserve(rows.size());
        for (const auto& row : rows) {
            result.push_back({row.id, row.depth, row.text, row.expanded, row.has_children,
                              selection && *selection == row.id,
                              focused_ && selection && *selection == row.id, true});
        }
        return result;
    }

    [[nodiscard]] bool render(Scene& scene) {
        const auto rows = model_->visible_rows();
        list_.set_item_count(rows.size());
        if (bounds_.width <= 0.0F || bounds_.height <= 0.0F || style_.row_height <= 0.0F) return true;
        if (!scene.push_clip(bounds_)) return false;
        bool ok = scene.rect({bounds_, style_.background, 0.0F});
        const auto range = list_.visible_range();
        const auto selection = model_->selection();
        for (std::size_t i = range.first; ok && i < range.last; ++i) {
            const auto& row = rows[i];
            const float y = bounds_.y + list_.row_top(i) - list_.scroll_offset();
            const Rect row_bounds{bounds_.x, y, bounds_.width, style_.row_height};
            const bool selected = selection && *selection == row.id;
            if (selected) ok = scene.rect({row_bounds, style_.selected_background, 0.0F});
            if (!ok) break;
            const float left = bounds_.x + static_cast<float>(row.depth) * style_.indent;
            if (row.has_children) {
                const std::string glyph = row.expanded ? "v" : ">";
                ok = scene.text({{left + 3.0F, y + (style_.row_height - style_.text_size) * 0.5F},
                                 glyph, style_.twisty, style_.text_size});
            }
            if (ok) ok = scene.text({{left + style_.twisty_width + 4.0F,
                                      y + (style_.row_height - style_.text_size) * 0.5F},
                                     row.text, selected ? style_.selected_foreground : style_.foreground,
                                     style_.text_size});
            if (ok && selected && focused_)
                ok = scene.rect({{row_bounds.x, row_bounds.y, row_bounds.width, 1.0F}, style_.focus_border, 0.0F});
        }
        const bool popped = scene.pop_clip();
        return ok && popped;
    }

private:
    TreeModel* model_;
    TreeViewStyle style_;
    Rect bounds_{};
    VirtualListModel list_{};
    bool focused_{};

    void normalize() noexcept {
        if (style_.row_height < 0.0F) style_.row_height = 0.0F;
        if (style_.indent < 0.0F) style_.indent = 0.0F;
        if (style_.twisty_width < 0.0F) style_.twisty_width = 0.0F;
        if (style_.text_size < 0.0F) style_.text_size = 0.0F;
        if (bounds_.width < 0.0F) bounds_.width = 0.0F;
        if (bounds_.height < 0.0F) bounds_.height = 0.0F;
    }
    void update_viewport() noexcept {
        list_.set_row_height(style_.row_height);
        list_.set_viewport_height(bounds_.height);
        list_.set_item_count(model_->visible_rows().size());
    }
    void scroll_to_selection() noexcept {
        const auto selection = model_->selection();
        if (!selection) return;
        const auto rows = model_->visible_rows();
        const auto it = std::find_if(rows.begin(), rows.end(), [selection](const TreeRow& row) { return row.id == *selection; });
        if (it != rows.end()) list_.ensure_visible(static_cast<std::size_t>(it - rows.begin()));
    }
    void ensure_row_visible(std::size_t index) noexcept {
        list_.set_item_count(model_->visible_rows().size());
        list_.ensure_visible(index);
    }
};

} // namespace cx::gpui
