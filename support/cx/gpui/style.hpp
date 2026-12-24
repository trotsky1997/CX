#pragma once
#include "layout.hpp"
#include <cmath>
#include <optional>
#include <stdexcept>
#include <utility>

namespace cx::gpui {

struct Length {
    enum class Unit { automatic, pixels, percent };
    Unit unit{Unit::automatic};
    float value{};
    [[nodiscard]] std::optional<float> resolve(float available) const noexcept {
        if (unit == Unit::automatic) return std::nullopt;
        return detail::finite_nonnegative(unit == Unit::percent ? available * value : value);
    }
};
[[nodiscard]] inline Length px(float value) {
    if (!std::isfinite(value) || value < 0) throw std::invalid_argument("pixel length must be finite and nonnegative");
    return {Length::Unit::pixels, value};
}
[[nodiscard]] inline Length percent(float value) {
    if (!std::isfinite(value) || value < 0) throw std::invalid_argument("percentage must be finite and nonnegative");
    return {Length::Unit::percent, value / 100.0f};
}
[[nodiscard]] inline Color rgb(std::uint32_t value) noexcept {
    return {static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 8), static_cast<std::uint8_t>(value), 255};
}
struct PaintStyle {
    std::optional<Color> background, foreground, border;
    PaintStyle& bg(Color value) { background = value; return *this; }
    PaintStyle& text_color(Color value) { foreground = value; return *this; }
    PaintStyle& border_color(Color value) { border = value; return *this; }
};
enum class Justify { start, center, end, space_between, space_around, space_evenly };
struct Style {
    Length width{}, height{};
    Size minimum{};
    Size maximum{1.0e30f, 1.0e30f};
    Insets padding{}, margin{};
    Axis axis{Axis::vertical};
    Alignment items{Alignment::stretch};
    std::optional<Alignment> self;
    Justify justify{Justify::start};
    float gap{}, grow{}, shrink{1}, border_width{}, radius{};
    std::optional<float> font_size, line_height;
    PaintStyle paint{}, hover{}, focus{}, active{}, disabled{};
    bool visible{true}, display{true}, enabled{true};
    // Paint/layout position relative to the normal flow rectangle. Flow size
    // is unchanged; parent clipping and hit testing use the translated bounds.
    Point translation{};
};

template<class Derived>
class Styled {
public:
    [[nodiscard]] const Style& style() const noexcept { return style_; }
    Derived& style(Style value) { style_ = std::move(value); return derived(); }
    Derived& w(Length value) { style_.width = value; return derived(); }
    Derived& h(Length value) { style_.height = value; return derived(); }
    Derived& w(float value) { return w(cx::gpui::px(value)); }
    Derived& h(float value) { return h(cx::gpui::px(value)); }
    Derived& w_full() { return w(percent(100)); }
    Derived& h_full() { return h(percent(100)); }
    Derived& size(float width, float height) { return w(width).h(height); }
    Derived& size_full() { return w_full().h_full(); }
    Derived& min_size(Size value) { style_.minimum = value; return derived(); }
    Derived& max_size(Size value) { style_.maximum = value; return derived(); }
    Derived& flex() { return derived(); }
    Derived& flex_row() { style_.axis = Axis::horizontal; return derived(); }
    Derived& flex_col() { style_.axis = Axis::vertical; return derived(); }
    Derived& grow(float value = 1) { style_.grow = nonnegative(value); return derived(); }
    Derived& shrink(float value) { style_.shrink = nonnegative(value); return derived(); }
    Derived& gap(float value) { style_.gap = nonnegative(value); return derived(); }
    Derived& padding(Insets value) { style_.padding = value; return derived(); }
    Derived& margin(Insets value) { style_.margin = value; return derived(); }
    Derived& p(float value) { const auto v = nonnegative(value); return padding({v,v,v,v}); }
    Derived& px(float value) { const auto v = nonnegative(value); style_.padding.left = style_.padding.right = v; return derived(); }
    Derived& py(float value) { const auto v = nonnegative(value); style_.padding.top = style_.padding.bottom = v; return derived(); }
    Derived& m(float value) { const auto v = nonnegative(value); return margin({v,v,v,v}); }
    Derived& items(Alignment value) { style_.items = value; return derived(); }
    Derived& items_start() { return items(Alignment::start); }
    Derived& items_center() { return items(Alignment::center); }
    Derived& items_end() { return items(Alignment::end); }
    Derived& items_stretch() { return items(Alignment::stretch); }
    Derived& align_self(Alignment value) { style_.self = value; return derived(); }
    Derived& justify(Justify value) { style_.justify = value; return derived(); }
    Derived& justify_start() { return justify(Justify::start); }
    Derived& justify_center() { return justify(Justify::center); }
    Derived& justify_end() { return justify(Justify::end); }
    Derived& justify_between() { return justify(Justify::space_between); }
    Derived& justify_around() { return justify(Justify::space_around); }
    Derived& justify_evenly() { return justify(Justify::space_evenly); }
    Derived& bg(Color value) { style_.paint.background = value; return derived(); }
    Derived& text_color(Color value) { style_.paint.foreground = value; return derived(); }
    Derived& border(float width, Color color) { style_.border_width = nonnegative(width); style_.paint.border = color; return derived(); }
    Derived& rounded(float value) { style_.radius = nonnegative(value); return derived(); }
    Derived& text_size(float value) { style_.font_size = nonnegative(value); return derived(); }
    Derived& line_height(float value) { style_.line_height = nonnegative(value); return derived(); }
    Derived& hover(PaintStyle value) { style_.hover = std::move(value); return derived(); }
    Derived& focused_style(PaintStyle value) { style_.focus = std::move(value); return derived(); }
    Derived& active_style(PaintStyle value) { style_.active = std::move(value); return derived(); }
    Derived& disabled_style(PaintStyle value) { style_.disabled = std::move(value); return derived(); }
    Derived& visible(bool value) { style_.visible = value; return derived(); }
    Derived& display(bool value) { style_.display = value; return derived(); }
    Derived& enabled(bool value) { style_.enabled = value; return derived(); }
    Derived& translate(float x,float y) {
        if(!std::isfinite(x) || !std::isfinite(y))
            throw std::invalid_argument("element translation must be finite");
        style_.translation={x,y}; return derived();
    }
protected:
    Style style_{};
private:
    Derived& derived() { return static_cast<Derived&>(*this); }
    static float nonnegative(float value) {
        if (!std::isfinite(value) || value < 0) throw std::invalid_argument("style value must be finite and nonnegative");
        return value;
    }
};
} // namespace cx::gpui
