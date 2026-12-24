#pragma once

#include "actions.hpp"
#include "menu_model.hpp"
#include "scene.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace cx::gpui {

struct MenuActionContext {
    ViewId target{};
    std::string context;
};

struct MenuStyle {
    float width{240};
    float row_height{28};
    float separator_height{9};
    float padding{6};
    float font_size{14};
    Color background{38, 40, 45};
    Color highlight{57, 78, 112};
    Color foreground{240, 240, 244};
    Color muted{145, 148, 156};
    Color divider{75, 78, 86};
};

// A single popup level is displayed at a time. Submenus replace that level.
// The host routes input to the open view and dispatches actions to the target.
class MenuView {
public:
    using Dispatch = std::function<void(ViewId, const Action&)>;

    explicit MenuView(MenuModel model, Dispatch dispatch, MenuStyle style = {})
        : initial_(std::move(model)), model_(initial_), dispatch_(std::move(dispatch)),
          style_(style) {
        style_.width = positive(style_.width, 240);
        style_.row_height = positive(style_.row_height, 28);
        style_.separator_height = positive(style_.separator_height, 9);
        style_.font_size = positive(style_.font_size, 14);
        style_.padding = std::isfinite(style_.padding) ? std::max(0.0F, style_.padding) : 6;
    }

    void replace_model(MenuModel model) {
        initial_ = std::move(model);
        model_ = initial_;
        pressed_.reset();
    }

    void open(Point origin, MenuActionContext context = {}) {
        origin_ = {detail::finite_or_zero(origin.x), detail::finite_or_zero(origin.y)};
        context_ = std::move(context);
        model_ = initial_;
        pressed_.reset();
        open_ = true;
    }

    void close() noexcept {
        open_ = false;
        pressed_.reset();
    }

    [[nodiscard]] bool is_open() const noexcept { return open_; }
    [[nodiscard]] const MenuModel& model() const noexcept { return model_; }

    [[nodiscard]] Rect bounds() const noexcept {
        if (!open_) return {};
        float height = 2 * style_.padding;
        for (const auto& item : model_.items()) height += row_height(item);
        return {origin_.x, origin_.y, style_.width, height};
    }

    [[nodiscard]] std::optional<Rect> row_bounds(std::size_t index) const noexcept {
        if (!open_ || index >= model_.items().size()) return std::nullopt;
        float y = origin_.y + style_.padding;
        for (std::size_t i = 0; i < index; ++i) y += row_height(model_.items()[i]);
        return Rect{origin_.x + style_.padding, y,
                    std::max(0.0F, style_.width - 2 * style_.padding),
                    row_height(model_.items()[index])};
    }

    [[nodiscard]] std::optional<std::size_t> hit_test(Point point) const noexcept {
        if (!open_ || !std::isfinite(point.x) || !std::isfinite(point.y)) return std::nullopt;
        for (std::size_t i = 0; i < model_.items().size(); ++i) {
            const auto row = row_bounds(i);
            if (row && contains(*row, point)) return i;
        }
        return std::nullopt;
    }

    // Returns false if the scene runs out of space. Earlier commands remain.
    [[nodiscard]] bool draw(Scene& scene) const {
        if (!open_) return true;
        if (!scene.rect({bounds(), style_.background, 4})) return false;
        float y = origin_.y + style_.padding;
        const auto selected = model_.selected_index();
        const auto& items = model_.items();
        const float width = std::max(0.0F, style_.width - 2 * style_.padding);
        const float x = origin_.x + style_.padding;
        for (std::size_t i = 0; i < items.size(); ++i) {
            const auto& item = items[i];
            const float height = row_height(item);
            if (item.kind == MenuItem::Kind::separator) {
                if (!scene.rect({{x + 4, y + height / 2, std::max(0.0F, width - 8), 1},
                                 style_.divider, 0})) return false;
            } else {
                if (item.enabled && selected == i &&
                    !scene.rect({{x, y, width, height}, style_.highlight, 3})) return false;
                const Color color = item.enabled ? style_.foreground : style_.muted;
                const float baseline = y + (height + style_.font_size) / 2 - 2;
                const float label_x = x + style_.font_size + 8;
                if (item.checked && !scene.text({{x + 3, baseline}, "\u2713", color,
                                                   style_.font_size})) return false;
                if (!scene.text({{label_x, baseline}, item.label, color, style_.font_size}))
                    return false;
                if (item.kind == MenuItem::Kind::submenu) {
                    if (!scene.text({{x + width - style_.font_size, baseline}, ">", color,
                                     style_.font_size})) return false;
                } else if (!item.accelerator.empty()) {
                    const float right = x + width - 4;
                    const float text_width = static_cast<float>(item.accelerator.size()) *
                                             style_.font_size * 0.55F;
                    if (!scene.text({{right - text_width, baseline}, item.accelerator,
                                     style_.muted, style_.font_size})) return false;
                }
            }
            y += height;
        }
        return true;
    }

    // Closed views open with Enter, Space or Down when the host routes the key
    // here. The supplied origin and context are used for this keyboard opening.
    bool handle_key(const KeyEvent& event, Point origin = {}, MenuActionContext context = {}) {
        if (!event.pressed) return false;
        if (!open_) {
            if (event.repeat || event.modifiers != 0) return false;
            if (event.key != Key::enter && event.key != Key::space && event.key != Key::down)
                return false;
            open(origin, std::move(context));
            return true;
        }
        if (event.modifiers != 0) return false;
        switch (event.key) {
        case Key::down: model_.move_next(); break;
        case Key::up: model_.move_previous(); break;
        case Key::home: select_edge(false); break;
        case Key::end: select_edge(true); break;
        case Key::right: model_.enter_submenu(); pressed_.reset(); break;
        case Key::left: model_.leave_submenu(); pressed_.reset(); break;
        case Key::escape:
            if (!event.repeat) {
                pressed_.reset();
                if (!model_.leave_submenu()) close();
            }
            break;
        case Key::enter:
        case Key::space:
            if (!event.repeat) activate_selected();
            break;
        default: return false;
        }
        return true;
    }

    bool handle_pointer(const PointerEvent& event) {
        if (!open_) return false;
        if (event.kind == PointerEvent::Kind::leave) {
            pressed_.reset();
            return false;
        }
        const auto hit = hit_test(event.position);
        if (event.kind == PointerEvent::Kind::down && event.button == MouseButton::left) {
            pressed_.reset();
            if (!std::isfinite(event.position.x) || !std::isfinite(event.position.y) ||
                !contains(bounds(), event.position)) {
                close();
                return false;
            }
            if (hit && select(*hit)) pressed_ = hit;
            return true;
        }
        if (event.kind == PointerEvent::Kind::move) {
            if (hit) select(*hit);
            return contains(bounds(), event.position);
        }
        if (event.kind == PointerEvent::Kind::up && event.button == MouseButton::left) {
            const auto down = pressed_;
            pressed_.reset();
            if (down && hit == down && select(*hit)) activate_selected();
            return contains(bounds(), event.position) || down.has_value();
        }
        return std::isfinite(event.position.x) && std::isfinite(event.position.y) &&
               contains(bounds(), event.position);
    }

    bool handle(const InputEvent& event) {
        if (const auto* key = std::get_if<KeyEvent>(&event)) return handle_key(*key);
        if (const auto* pointer = std::get_if<PointerEvent>(&event)) return handle_pointer(*pointer);
        return false;
    }

private:
    static float positive(float value, float fallback) noexcept {
        return std::isfinite(value) && value > 0 ? value : fallback;
    }

    [[nodiscard]] float row_height(const MenuItem& item) const noexcept {
        return item.kind == MenuItem::Kind::separator ? style_.separator_height : style_.row_height;
    }

    bool select(std::size_t index) {
        const auto& items = model_.items();
        if (index >= items.size() || !items[index].enabled ||
            items[index].kind == MenuItem::Kind::separator) return false;
        for (std::size_t n = 0; n < items.size(); ++n) {
            if (model_.selected_index() == index) return true;
            if (!model_.move_next()) return false;
        }
        return model_.selected_index() == index;
    }

    void select_edge(bool last) {
        const auto& items = model_.items();
        for (std::size_t n = 0; n < items.size(); ++n) {
            const auto i = last ? items.size() - 1 - n : n;
            if (items[i].enabled && items[i].kind != MenuItem::Kind::separator) {
                select(i);
                return;
            }
        }
    }

    void activate_selected() {
        pressed_.reset();
        if (model_.enter_submenu()) return;
        auto id = model_.activate();
        if (!id) return;
        auto dispatch = dispatch_;
        auto context = context_;
        close();
        if (dispatch) dispatch(context.target, Action::named(std::move(*id), context));
    }

    MenuModel initial_;
    MenuModel model_;
    Dispatch dispatch_;
    MenuStyle style_;
    Point origin_{};
    MenuActionContext context_{};
    std::optional<std::size_t> pressed_;
    bool open_{};
};

} // namespace cx::gpui
