// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "element_accessibility.hpp"
#include "view_context.hpp"
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

namespace cx::gpui {
struct SliderRange {
    double minimum = 0, maximum = 100, step = 1;
};
struct SliderStyle {
    Color track{75, 82, 97, 255}, fill{82, 145, 240, 255};
    Color thumb{234, 239, 248, 255}, active_thumb{161, 201, 255, 255};
    Color disabled_track{65, 67, 73, 255}, disabled_thumb{120, 124, 133, 255};
    Color focus{121, 178, 255, 255};
    float width = 200, height = 32, track_height = 4, thumb_diameter = 16;
};
struct SliderGeometry { Rect track, fill, thumb; };
class SliderState {
public:
    enum class Result { ignored, handled, changed };
    explicit SliderState(SliderRange range = {}, double initial = 0, SliderStyle style = {});
    [[nodiscard]] const SliderRange& range() const noexcept { return range_; }
    [[nodiscard]] double value() const noexcept { return value_; }
    [[nodiscard]] bool dragging() const noexcept { return dragging_; }
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }
    [[nodiscard]] const SliderStyle& style() const noexcept { return style_; }
    bool set_value(double);
    bool set_range(SliderRange);
    void set_enabled(bool value) noexcept { enabled_ = value; if (!value) dragging_ = false; }
    [[nodiscard]] Size measure(Size) const noexcept;
    void layout(Rect bounds) noexcept { bounds_ = detail::normalized(bounds); }
    [[nodiscard]] SliderGeometry geometry() const noexcept;
    [[nodiscard]] bool paint(Scene&) const;
    Result handle(const InputEvent&);
    [[nodiscard]] std::string value_text() const;
private:
    double bounded(double) const;
    bool pointer_value(float x);
    bool adjust(bool increase);
    SliderRange range_;
    SliderStyle style_;
    double value_ = 0;
    Rect bounds_{};
    bool enabled_ = true, dragging_ = false;
    float drag_offset_ = 0;
};
struct SliderSetValue {
    static constexpr std::string_view action_name = "gpui.slider.set-value";
    double value;
};
// Factory for the existing declarative accessibility dispatcher. Numeric parsing
// uses the same bounded finite-value setter as keyboard/pointer changes.
[[nodiscard]] std::optional<Action> slider_accessibility_action(std::string_view name, const AccessibilityAction&);

// Keep this binding in the View model. Both model and retained Element callbacks
// own its shared state, so an ElementTree rebuild preserves the current value.
class Slider {
public:
    explicit Slider(SliderRange range = {}, double initial = 0, SliderStyle style = {})
        : state_(std::make_shared<SliderState>(range, initial, style)) {}
    [[nodiscard]] const std::shared_ptr<SliderState>& state() const noexcept { return state_; }
    [[nodiscard]] double value() const noexcept { return state_->value(); }
    bool set_value(double value) { return state_->set_value(value); }
    bool set_range(SliderRange range) { return state_->set_range(range); }
    void set_enabled(bool enabled) noexcept { state_->set_enabled(enabled); }
    [[nodiscard]] ElementAccessibilityMetadata accessibility(std::uint64_t id, std::string label) const;

    template<class Model>
    [[nodiscard]] Element render(Context<Model>& context, std::string id,
                                 std::type_identity_t<std::function<void(Model&, double)>> on_change = {}) const {
        const auto state = state_;
        auto element = Element::custom(
            [state](Size available) { return state->measure(available); },
            [state](Scene& scene, Rect bounds) { state->layout(bounds); return state->paint(scene); });
        element.id(std::move(id)).focusable().pointer_capture().key_context("slider").enabled(state->enabled());
        element.border(1, Color{0, 0, 0, 0}).rounded(3).focused_style(PaintStyle{}.border_color(state->style().focus));
        element.on_input(context.listener([state, on_change](Model& model, const InputEvent& event, Context<Model>& ctx) {
            const auto result = state->handle(event);
            if (result == SliderState::Result::ignored) return;
            if (result == SliderState::Result::changed) {
                ctx.notify();
                if (on_change) on_change(model, state->value());
            }
            ctx.stop_propagation();
            // Pointer default handling supplies focus/capture and its release.
            if (std::holds_alternative<KeyEvent>(event)) ctx.prevent_default();
        }));
        element.template on_action<SliderSetValue>(context.listener(
            [state, on_change](Model& model, const SliderSetValue& request, Context<Model>& ctx) {
                if (!state->enabled()) { ctx.propagate(); return; }
                if (state->set_value(request.value)) {
                    ctx.notify();
                    if (on_change) on_change(model, state->value());
                }
                ctx.stop_propagation();
            }));
        return element;
    }
private:
    std::shared_ptr<SliderState> state_;
};
} // namespace cx::gpui
