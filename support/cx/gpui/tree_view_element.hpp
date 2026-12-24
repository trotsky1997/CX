#pragma once

#include "element.hpp"
#include "tree_view.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace cx::gpui {

struct TreeSelectionChanged {
    std::optional<TreeNodeId> previous;
    std::optional<TreeNodeId> selected;
};

struct TreeMoveSubtree {
    static constexpr std::string_view action_name = "gpui.tree-view.move-subtree";
    TreeNodeId source{};
    TreeNodeId destination_parent{};
    std::size_t position{};
};

// Owns the model and the original scene-rendered view for the lifetime of
// every element built from this state. Access on the UI thread.
class TreeViewState {
public:
    using SelectionListener = std::function<void(const TreeSelectionChanged&, EventContext&)>;
    using RepaintListener = std::function<void()>;

    explicit TreeViewState(std::shared_ptr<TreeModel> model, TreeViewStyle style = {})
        : model_(std::move(model)), view_(require_model(model_), style) {}

    TreeViewState(const TreeViewState&) = delete;
    TreeViewState& operator=(const TreeViewState&) = delete;

    [[nodiscard]] TreeModel& model() noexcept { return *model_; }
    [[nodiscard]] const TreeModel& model() const noexcept { return *model_; }
    [[nodiscard]] TreeView& view() noexcept { return view_; }
    [[nodiscard]] const TreeView& view() const noexcept { return view_; }

    void on_selection_changed(SelectionListener listener) { selection_listener_ = std::move(listener); }
    void on_repaint(RepaintListener listener) { repaint_listener_ = std::move(listener); }

    void request_repaint() const {
        const auto listener = repaint_listener_;
        if (listener) listener();
    }

    // TreeModel::select and navigate can succeed without changing selection.
    // Compare the actual IDs, including changes caused by collapsing a branch.
    template<class Function>
    void interact(Function&& function, EventContext& context) {
        const auto previous = model_->selection();
        const bool changed = std::forward<Function>(function)();
        const auto selected = model_->selection();
        if (changed || previous != selected) request_repaint();
        if (previous != selected) {
            const auto listener = selection_listener_;
            if (listener) listener(TreeSelectionChanged{previous, selected}, context);
        }
    }

    void set_viewport(Rect bounds) {
        const auto old = view_.bounds();
        // Reapplying bounds on every paint would scroll back to the selection.
        if (old.x != bounds.x || old.y != bounds.y || old.width != bounds.width || old.height != bounds.height)
            view_.set_bounds(bounds);
    }

private:
    static TreeModel& require_model(const std::shared_ptr<TreeModel>& model) {
        if (!model) throw std::invalid_argument("tree view requires a model");
        return *model;
    }

    std::shared_ptr<TreeModel> model_;
    TreeView view_;
    SelectionListener selection_listener_;
    RepaintListener repaint_listener_;
};

// The key is the stable declarative element ID used by ElementTree for focus
// and interaction restoration when the element tree is rebuilt.
[[nodiscard]] inline Element tree_view_element(std::string key, std::shared_ptr<TreeViewState> state) {
    if (!state) throw std::invalid_argument("tree view element requires state");
    auto element = Element::custom(
        [state](Size available) {
            const auto& style = state->view().style();
            const auto rows = state->model().visible_rows();
            float width = 0.0F;
            for (const auto& row : rows) {
                const float label_width = static_cast<float>(row.text.size()) * style.text_size * 0.6F;
                const float row_width = static_cast<float>(row.depth) * style.indent + style.twisty_width + 4.0F + label_width;
                if (row_width > width) width = row_width;
            }
            const float height = static_cast<float>(rows.size()) * style.row_height;
            return Size{std::max(0.0F, std::min(width, available.width)),
                        std::max(0.0F, std::min(height, available.height))};
        },
        [state](Scene& scene, Rect bounds) {
            state->set_viewport(bounds);
            return state->view().render(scene);
        });
    element.id(std::move(key)).key_context("TreeView").focusable();
    element.on_action<TreeMoveSubtree>([state](const TreeMoveSubtree& action, EventContext& context) {
        state->interact([&] {
            const bool moved = state->view().move_subtree(action.source, action.destination_parent, action.position);
            if (!moved) context.propagate();
            return moved;
        }, context);
    });
    element.on_input([state](const InputEvent& event, EventContext& context) {
        if (const auto* pointer = std::get_if<PointerEvent>(&event)) {
            auto& view = state->view();
            if (pointer->kind == PointerEvent::Kind::down && pointer->button == MouseButton::left &&
                view.bounds().contains(pointer->position.x, pointer->position.y)) {
                view.focus();
                state->interact([&] { return view.pointer_down(pointer->position); }, context);
                state->request_repaint();
            } else if (pointer->kind == PointerEvent::Kind::wheel &&
                       view.bounds().contains(pointer->position.x, pointer->position.y)) {
                const float before = view.scroll_offset();
                view.scroll_by(pointer->wheel_y);
                if (view.scroll_offset() != before) state->request_repaint();
            }
            return;
        }
        const auto* key_event = std::get_if<KeyEvent>(&event);
        if (!key_event || !key_event->pressed || key_event->modifiers != 0) return;
        switch (key_event->key) {
        case Key::up: case Key::down: case Key::home: case Key::end: case Key::left: case Key::right:
            if (!state->view().focused()) {
                state->view().focus();
                state->request_repaint();
            }
            state->interact([&] { return state->view().key_down(key_event->key); }, context);
            context.prevent_default();
            context.stop_propagation();
            break;
        default: break;
        }
    });
    return element;
}

} // namespace cx::gpui
