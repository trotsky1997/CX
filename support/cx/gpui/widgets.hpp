#pragma once

#include "geometry.hpp"
#include "scene.hpp"

#include <functional>
#include <string>
#include <utility>

namespace cx::gpui {

struct WidgetStyle {
    Color foreground{};
    Color background{};
    Color disabled_foreground{};
    Color disabled_background{};
    Color hover_background{};
    Color focus_color{};
    float font_size{14.0f};
    float padding{8.0f};
    float corner_radius{4.0f};
};

class Widget {
public:
    explicit Widget(WidgetStyle style = {}) : style_(std::move(style)) {}
    virtual ~Widget() = default;

    void set_bounds(Rect bounds) noexcept { bounds_ = bounds; }
    [[nodiscard]] Rect bounds() const noexcept { return bounds_; }
    void set_enabled(bool enabled) noexcept {
        enabled_ = enabled;
        if (!enabled_) {
            pressed_ = false;
            focused_ = false;
        }
    }
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }
    void set_hovered(bool hovered) noexcept { hovered_ = enabled_ && hovered; }
    [[nodiscard]] bool hovered() const noexcept { return hovered_; }
    void set_focused(bool focused) noexcept { focused_ = enabled_ && focused; }
    [[nodiscard]] bool focused() const noexcept { return focused_; }

    virtual void draw(Scene& scene) const = 0;
    virtual bool pointer_press(Point point) noexcept {
        if (!enabled_ || !contains(bounds_, point)) return false;
        pressed_ = true;
        focused_ = true;
        return true;
    }
    virtual bool pointer_release(Point point) noexcept {
        const bool was_pressed = pressed_;
        pressed_ = false;
        return enabled_ && was_pressed && contains(bounds_, point);
    }
    virtual bool activate() { return enabled_; }

protected:
    [[nodiscard]] Color text_color() const noexcept {
        return enabled_ ? style_.foreground : style_.disabled_foreground;
    }
    [[nodiscard]] Color fill_color() const noexcept {
        return enabled_ && hovered_ ? style_.hover_background
                                    : (enabled_ ? style_.background : style_.disabled_background);
    }
    WidgetStyle style_;
    Rect bounds_{};
    bool enabled_{true};
    bool hovered_{false};
    bool focused_{false};
    bool pressed_{false};
};

class Label final : public Widget {
public:
    explicit Label(std::string text, WidgetStyle style = {})
        : Widget(std::move(style)), text_(std::move(text)) {}
    void set_text(std::string text) { text_ = std::move(text); }
    [[nodiscard]] const std::string& text() const noexcept { return text_; }
    void draw(Scene& scene) const override {
        scene.text(DrawText{{bounds_.x + style_.padding, bounds_.y + style_.padding},
                            text_, text_color(), style_.font_size});
    }
private:
    std::string text_;
};

class Button final : public Widget {
public:
    using Callback = std::function<void()>;
    explicit Button(std::string text, Callback callback = {}, WidgetStyle style = {})
        : Widget(std::move(style)), text_(std::move(text)), callback_(std::move(callback)) {}
    void set_text(std::string text) { text_ = std::move(text); }
    void set_callback(Callback callback) { callback_ = std::move(callback); }
    void draw(Scene& scene) const override {
        scene.rect(DrawRect{bounds_, fill_color(), style_.corner_radius});
        scene.text(DrawText{{bounds_.x + style_.padding, bounds_.y + style_.padding},
                            text_, text_color(), style_.font_size});
    }
    bool pointer_release(Point point) noexcept override {
        const bool activate_now = Widget::pointer_release(point);
        if (activate_now && callback_) callback_();
        return activate_now;
    }
    bool activate() override {
        if (!Widget::activate()) return false;
        if (callback_) callback_();
        return true;
    }
private:
    std::string text_;
    Callback callback_;
};

class Checkbox final : public Widget {
public:
    using Callback = std::function<void(bool)>;
    explicit Checkbox(std::string text, bool checked = false, Callback callback = {},
                      WidgetStyle style = {})
        : Widget(std::move(style)), text_(std::move(text)), checked_(checked),
          callback_(std::move(callback)) {}
    [[nodiscard]] bool checked() const noexcept { return checked_; }
    void set_checked(bool checked) {
        if (checked_ == checked) return;
        checked_ = checked;
        if (callback_) callback_(checked_);
    }
    void set_callback(Callback callback) { callback_ = std::move(callback); }
    void draw(Scene& scene) const override {
        scene.rect(DrawRect{bounds_, fill_color(), style_.corner_radius});
        scene.text(DrawText{{bounds_.x + style_.padding, bounds_.y + style_.padding},
                            std::string(checked_ ? "[x] " : "[ ] ") + text_,
                            text_color(), style_.font_size});
    }
    bool pointer_release(Point point) noexcept override {
        if (!Widget::pointer_release(point)) return false;
        set_checked(!checked_);
        return true;
    }
    bool activate() override {
        if (!Widget::activate()) return false;
        set_checked(!checked_);
        return true;
    }
private:
    std::string text_;
    bool checked_{false};
    Callback callback_;
};

} // namespace cx::gpui
