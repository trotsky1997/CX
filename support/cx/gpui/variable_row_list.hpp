#pragma once

#include "element.hpp"
#include "scroll.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cx::gpui {

struct VariableRow {
    std::uint64_t id{};
    float height{};
};

struct VariableRowRange {
    std::size_t first{};
    std::size_t last{}; // Half-open range.
};

// Bounded prefix-sum layout for variable-height rows. Row identity is stable
// across replacement and reorder; offsets and measurements are logical pixels.
class VariableRowListModel {
public:
    static constexpr float max_dimension = 1.0e30F;

    explicit VariableRowListModel(std::vector<VariableRow> rows = {},
                                  float viewport_height = 0.0F,
                                  std::size_t overscan = 1) {
        set_viewport_height(viewport_height);
        overscan_ = overscan;
        (void)set_rows(std::move(rows));
    }

    [[nodiscard]] bool set_rows(std::vector<VariableRow> rows) {
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].id == 0) return false;
            for (std::size_t j = 0; j < i; ++j)
                if (rows[i].id == rows[j].id) return false;
            rows[i].height = dimension(rows[i].height);
        }
        rows_ = std::move(rows);
        rebuild_prefix();
        if (selected_id_ && !index_of(*selected_id_)) selected_id_.reset();
        clamp_offset();
        return true;
    }

    [[nodiscard]] const std::vector<VariableRow>& rows() const noexcept { return rows_; }
    [[nodiscard]] float content_height() const noexcept { return prefix_.empty() ? 0.0F : prefix_.back(); }
    [[nodiscard]] float viewport_height() const noexcept { return viewport_height_; }
    [[nodiscard]] float scroll_offset() const noexcept { return scroll_offset_; }
    [[nodiscard]] float max_scroll_offset() const noexcept {
        return std::max(0.0F, content_height() - viewport_height_);
    }
    [[nodiscard]] std::optional<std::uint64_t> selected_id() const noexcept { return selected_id_; }
    void set_overscan(std::size_t rows) noexcept { overscan_ = rows; }
    void set_viewport_height(float height) noexcept {
        viewport_height_ = dimension(height);
        clamp_offset();
    }
    void set_scroll_offset(float offset) noexcept {
        scroll_offset_ = std::clamp(finite(offset), 0.0F, max_scroll_offset());
    }
    void scroll_by(float delta) noexcept { set_scroll_offset(scroll_offset_ + finite(delta)); }

    [[nodiscard]] float row_top(std::size_t index) const noexcept {
        return index < rows_.size() ? prefix_[index] : content_height();
    }
    [[nodiscard]] float row_bottom(std::size_t index) const noexcept {
        return index < rows_.size() ? prefix_[index + 1] : content_height();
    }
    [[nodiscard]] VariableRowRange visible_range() const noexcept {
        if (rows_.empty() || viewport_height_ <= 0.0F) return {};
        auto first = lower_bound(scroll_offset_);
        auto last = lower_bound(std::min(content_height(), scroll_offset_ + viewport_height_));
        if (last < rows_.size() && row_top(last) < scroll_offset_ + viewport_height_) ++last;
        first = first > overscan_ ? first - overscan_ : 0;
        last = std::min(rows_.size(), last + std::min(overscan_, rows_.size() - last));
        return {first, last};
    }
    [[nodiscard]] float ensure_visible(std::size_t index) noexcept {
        if (index >= rows_.size() || viewport_height_ <= 0.0F) return scroll_offset_;
        const auto top = row_top(index), bottom = row_bottom(index);
        // Like a fixed-height list, reveal the leading edge when a row
        // cannot fit; repeated selection must not alternate scroll offsets.
        if (bottom - top > viewport_height_ || top < scroll_offset_) scroll_offset_ = top;
        else if (bottom > scroll_offset_ + viewport_height_)
            scroll_offset_ = bottom - viewport_height_;
        clamp_offset();
        return scroll_offset_;
    }
    [[nodiscard]] bool select(std::optional<std::uint64_t> id) noexcept {
        if (id && !index_of(*id)) return false;
        selected_id_ = id;
        if (id) (void)ensure_visible(*index_of(*id));
        return true;
    }
    [[nodiscard]] bool move_selection(int delta) noexcept {
        if (rows_.empty()) return false;
        std::size_t index = selected_id_ ? *index_of(*selected_id_) : (delta < 0 ? rows_.size() - 1 : 0);
        if (!selected_id_) {
            selected_id_ = rows_[index].id;
            (void)ensure_visible(index);
            return true;
        }
        if (delta < 0) {
            const auto amount = static_cast<std::size_t>(-static_cast<long long>(delta));
            index = amount > index ? 0 : index - amount;
        } else if (delta > 0) {
            const auto amount = static_cast<std::size_t>(delta);
            index = amount >= rows_.size() - index ? rows_.size() - 1 : index + amount;
        }
        selected_id_ = rows_[index].id;
        (void)ensure_visible(index);
        return true;
    }
    [[nodiscard]] std::optional<std::size_t> index_of(std::uint64_t id) const noexcept {
        for (std::size_t i = 0; i < rows_.size(); ++i) if (rows_[i].id == id) return i;
        return std::nullopt;
    }

private:
    std::vector<VariableRow> rows_;
    std::vector<float> prefix_{0.0F};
    float viewport_height_{};
    float scroll_offset_{};
    std::size_t overscan_{};
    std::optional<std::uint64_t> selected_id_;

    [[nodiscard]] static float finite(float value) noexcept {
        return std::isfinite(value) ? std::clamp(value, -max_dimension, max_dimension) : 0.0F;
    }
    [[nodiscard]] static float dimension(float value) noexcept { return std::max(0.0F, finite(value)); }
    [[nodiscard]] std::size_t lower_bound(float offset) const noexcept {
        if (rows_.empty()) return 0;
        const auto it = std::upper_bound(prefix_.begin() + 1, prefix_.end(), offset);
        return std::min(rows_.size(), static_cast<std::size_t>(it - (prefix_.begin() + 1)));
    }
    void rebuild_prefix() {
        prefix_.assign(1, 0.0F);
        prefix_.reserve(rows_.size() + 1);
        for (const auto& row : rows_) {
            const double next = static_cast<double>(prefix_.back()) + row.height;
            prefix_.push_back(static_cast<float>(std::min<double>(next, max_dimension)));
        }
    }
    void clamp_offset() noexcept { scroll_offset_ = std::clamp(scroll_offset_, 0.0F, max_scroll_offset()); }
};

struct VariableRowListActions {
    static constexpr const char* action_name = "cx.gpui.variable_row_list.select";
    std::uint64_t id{};
};

using VariableRowPainter = std::function<bool(Scene&, Rect, const VariableRow&, bool selected)>;

// Creates a normal GPUI custom element. The callback is invoked only for rows
// in the visible range (plus overscan), with stable content-space row geometry
// translated into viewport coordinates. The model must outlive the element.
[[nodiscard]] inline Element variable_row_list(
    VariableRowListModel& model, float viewport_height, VariableRowPainter paint_row,
    std::function<void(std::uint64_t, EventContext&)> on_select = {},
    std::string element_id = "variable-row-list",
    std::function<void(EventContext&)> on_changed = {}) {
    model.set_viewport_height(viewport_height);
    auto measure = [viewport_height](Size available) {
        const auto h = std::isfinite(viewport_height) ? std::max(0.0F, viewport_height) : 0.0F;
        return Size{std::max(0.0F, available.width), h};
    };
    auto painted_bounds=std::make_shared<std::optional<Rect>>();
    auto paint = [&model, painted_bounds, painter = std::move(paint_row)](Scene& scene, Rect bounds) {
        *painted_bounds=bounds;
        model.set_viewport_height(bounds.height);
        if(!scene.push_clip(bounds)) return false;
        const auto range = model.visible_range();
        bool ok = true;
        for (std::size_t i = range.first; i < range.last; ++i) {
            const auto& row = model.rows()[i];
            const float top = model.row_top(i) - model.scroll_offset();
            Rect rect{bounds.x, bounds.y + top, bounds.width, row.height};
            if (painter) ok = painter(scene, rect, row, model.selected_id() == row.id) && ok;
        }
        return scene.pop_clip() && ok;
    };
    Element element = Element::custom(std::move(measure), std::move(paint));
    element.id(std::move(element_id)).focusable().on_action<VariableRowListActions>(
        [&model, on_select, on_changed](const VariableRowListActions& action, EventContext& context) {
            if (model.select(action.id)) {
                if(on_select) on_select(action.id, context);
                if(on_changed) on_changed(context);
                context.prevent_default(); context.stop_propagation();
            }
        }).on_input([&model,painted_bounds,on_select,on_changed](const InputEvent& event, EventContext& context) {
            const auto previous=model.selected_id();
            const auto offset=model.scroll_offset();
            bool handled=false;
            if (const auto* pointer = std::get_if<PointerEvent>(&event)) {
                if (pointer->kind == PointerEvent::Kind::wheel) {
                    model.scroll_by(pointer->wheel_y); handled=true;
                } else if(pointer->kind==PointerEvent::Kind::down && pointer->button==MouseButton::left &&
                          *painted_bounds) {
                    const auto& bounds=**painted_bounds;
                    const auto y=pointer->position.y-bounds.y+model.scroll_offset();
                    if(pointer->position.x>=bounds.x && pointer->position.x<bounds.x+bounds.width &&
                       pointer->position.y>=bounds.y && pointer->position.y<bounds.y+bounds.height) {
                        for(std::size_t i=0;i<model.rows().size();++i)
                            if(y>=model.row_top(i) && y<model.row_bottom(i)) {
                                handled=model.select(model.rows()[i].id); break;
                            }
                    }
                }
            } else if (const auto* key = std::get_if<KeyEvent>(&event); key && key->pressed) {
                if (key->key == Key::up) handled=model.move_selection(-1);
                else if (key->key == Key::down) handled=model.move_selection(1);
                else if (key->key == Key::home) {
                    if (!model.rows().empty()) handled=model.select(model.rows().front().id);
                } else if (key->key == Key::end) {
                    if (!model.rows().empty()) handled=model.select(model.rows().back().id);
                }
            }
            if(handled) {
                if(previous!=model.selected_id() && model.selected_id() && on_select)
                    on_select(*model.selected_id(),context);
                if((previous!=model.selected_id() || offset!=model.scroll_offset()) && on_changed)
                    on_changed(context);
                context.prevent_default(); context.stop_propagation();
            }
        });
    return element;
}

} // namespace cx::gpui
