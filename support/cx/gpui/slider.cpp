// SPDX-License-Identifier: Apache-2.0
#include "slider.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace cx::gpui {
namespace {
void range_contract(SliderRange range) {
    if (!std::isfinite(range.minimum) || !std::isfinite(range.maximum) || !std::isfinite(range.step) ||
        range.maximum < range.minimum || range.step <= 0 || !std::isfinite(range.maximum - range.minimum) ||
        !std::isfinite((range.maximum - range.minimum) / range.step))
        throw std::invalid_argument("slider range must have finite ordered endpoints and a finite positive step");
}
bool finite(Point point) { return std::isfinite(point.x) && std::isfinite(point.y); }
}
SliderState::SliderState(SliderRange range, double initial, SliderStyle style) : range_(range), style_(style) {
    range_contract(range_);
    if (!std::isfinite(style.width) || !std::isfinite(style.height) || !std::isfinite(style.track_height) || !std::isfinite(style.thumb_diameter) ||
        style.width <= 0 || style.height <= 0 || style.track_height <= 0 || style.thumb_diameter <= 0)
        throw std::invalid_argument("slider dimensions must be finite and positive");
    value_ = bounded(initial);
}
double SliderState::bounded(double value) const {
    if (!std::isfinite(value)) throw std::invalid_argument("slider value must be finite");
    if (value <= range_.minimum) return range_.minimum;
    if (value >= range_.maximum) return range_.maximum;
    const auto snapped = range_.minimum + std::round((value - range_.minimum) / range_.step) * range_.step;
    return std::clamp(snapped, range_.minimum, range_.maximum);
}
bool SliderState::set_value(double value) {
    value = bounded(value);
    if (value == value_) return false;
    value_ = value; return true;
}
bool SliderState::set_range(SliderRange range) {
    range_contract(range);
    range_ = range; dragging_ = false;
    return set_value(value_);
}
Size SliderState::measure(Size available) const noexcept {
    return {std::min(style_.width, detail::nonnegative_dimension(available.width)),
            std::min(style_.height, detail::nonnegative_dimension(available.height))};
}
SliderGeometry SliderState::geometry() const noexcept {
    const auto diameter = std::min({style_.thumb_diameter, bounds_.width, bounds_.height});
    const auto height = std::min(style_.track_height, bounds_.height);
    const auto width = std::max(0.0f, bounds_.width - diameter);
    const auto center_y = bounds_.y + bounds_.height / 2;
    const auto fraction = range_.minimum == range_.maximum ? 0 : (value_ - range_.minimum) / (range_.maximum - range_.minimum);
    const auto fill = width * static_cast<float>(fraction);
    const Rect track{bounds_.x + diameter / 2, center_y - height / 2, width, height};
    return {track, {track.x, track.y, fill, height}, {track.x + fill - diameter / 2, center_y - diameter / 2, diameter, diameter}};
}
bool SliderState::paint(Scene& scene) const {
    if (empty(bounds_)) return true;
    const auto shapes = geometry();
    if (!scene.rect({shapes.track, enabled_ ? style_.track : style_.disabled_track, shapes.track.height / 2})) return false;
    if (enabled_ && !empty(shapes.fill) && !scene.rect({shapes.fill, style_.fill, shapes.fill.height / 2})) return false;
    return scene.rect({shapes.thumb, !enabled_ ? style_.disabled_thumb : dragging_ ? style_.active_thumb : style_.thumb, shapes.thumb.width / 2});
}
bool SliderState::pointer_value(float x) {
    const auto track = geometry().track;
    if (track.width <= 0) return false;
    const auto fraction = std::clamp(static_cast<double>((x - drag_offset_ - track.x) / track.width), 0.0, 1.0);
    return set_value(range_.minimum + fraction * (range_.maximum - range_.minimum));
}
bool SliderState::adjust(bool increase) {
    if (increase && value_ == range_.maximum) return false;
    if (!increase && value_ == range_.minimum) return false;
    auto tick = (value_ - range_.minimum) / range_.step;
    const auto nearest = std::round(tick);
    if (std::abs(tick - nearest) <= std::numeric_limits<double>::epsilon() * std::max(1.0, std::abs(tick)) * 4) tick = nearest;
    const auto next = increase ? std::floor(tick) + 1 : std::ceil(tick) - 1;
    const auto value = range_.minimum + next * range_.step;
    if (!std::isfinite(value)) return set_value(increase ? range_.maximum : range_.minimum);
    return set_value(value);
}
SliderState::Result SliderState::handle(const InputEvent& event) {
    if (const auto* pointer = std::get_if<PointerEvent>(&event)) {
        if (pointer->kind == PointerEvent::Kind::cancel) { const bool active = dragging_; dragging_ = false; return active ? Result::handled : Result::ignored; }
        if (!enabled_) return Result::ignored;
        if (pointer->kind == PointerEvent::Kind::down && pointer->button == MouseButton::left && finite(pointer->position) && contains(bounds_, pointer->position)) {
            const auto thumb = geometry().thumb;
            drag_offset_ = contains(thumb, pointer->position) ? pointer->position.x - (thumb.x + thumb.width / 2) : 0;
            dragging_ = true;
            return pointer_value(pointer->position.x) ? Result::changed : Result::handled;
        }
        if (!dragging_) return Result::ignored;
        if (pointer->kind == PointerEvent::Kind::up && pointer->button == MouseButton::left) {
            const bool changed = finite(pointer->position) && pointer_value(pointer->position.x);
            dragging_ = false; return changed ? Result::changed : Result::handled;
        }
        if (pointer->kind == PointerEvent::Kind::move)
            return finite(pointer->position) && pointer_value(pointer->position.x) ? Result::changed : Result::handled;
        return Result::ignored;
    }
    const auto* key = std::get_if<KeyEvent>(&event);
    if (!enabled_ || !key || !key->pressed || key->modifiers) return Result::ignored;
    bool changed = false;
    switch (key->key) {
    case Key::left: case Key::down: changed = adjust(false); break;
    case Key::right: case Key::up: changed = adjust(true); break;
    case Key::home: changed = set_value(range_.minimum); break;
    case Key::end: changed = set_value(range_.maximum); break;
    default: return Result::ignored;
    }
    return changed ? Result::changed : Result::handled;
}
std::string SliderState::value_text() const {
    std::array<char, 128> text{};
    const auto value = std::to_chars(text.data(), text.data() + text.size(), value_, std::chars_format::general,
                                     std::numeric_limits<double>::max_digits10);
    if (value.ec != std::errc{}) throw std::runtime_error("cannot format slider value");
    return {text.data(), value.ptr};
}
ElementAccessibilityMetadata Slider::accessibility(std::uint64_t id, std::string label) const {
    ElementAccessibilityMetadata result;
    result.id = id; result.role = AccessibilityRole::Slider; result.label = std::move(label); result.value = state_->value_text();
    result.focusable = state_->enabled(); result.value_action = std::string(SliderSetValue::action_name);
    return result;
}
std::optional<Action> slider_accessibility_action(std::string_view name, const AccessibilityAction& request) {
    const auto* change = std::get_if<AccessibilityValueChange>(&request);
    if (name != SliderSetValue::action_name || !change) return std::nullopt;
    double value = 0;
    const auto parsed = std::from_chars(change->value.data(), change->value.data() + change->value.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != change->value.data() + change->value.size() || !std::isfinite(value)) return std::nullopt;
    return Action::of(SliderSetValue{value});
}
} // namespace cx::gpui
