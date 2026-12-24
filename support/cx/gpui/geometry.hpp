#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace cx::gpui {

// Logical-pixel geometry primitives. All fields default to zero except Color::a.
// Rectangles are represented by an origin and dimensions. Negative dimensions
// are treated as zero by the rectangle operations; non-finite inputs are also
// made safe by replacing invalid values with zero. Coordinates are otherwise
// preserved, so callers should use finite coordinates for meaningful results.
struct Point {
    float x{};
    float y{};
};

struct Size {
    float width{};
    float height{};
};

struct Rect {
    float x{};
    float y{};
    float width{};
    float height{};
    [[nodiscard]] bool contains(double px,double py) const noexcept;
};

struct Insets {
    float top{};
    float right{};
    float bottom{};
    float left{};
};

struct Color {
    std::uint8_t r{};
    std::uint8_t g{};
    std::uint8_t b{};
    std::uint8_t a{255};
};

namespace detail {

[[nodiscard]] inline float finite_or_zero(float value) noexcept {
    return std::isfinite(value) ? value : 0.0F;
}

[[nodiscard]] inline float nonnegative_dimension(float value) noexcept {
    return std::max(0.0F, finite_or_zero(value));
}

[[nodiscard]] inline Rect normalized(Rect rect) noexcept {
    rect.x = finite_or_zero(rect.x);
    rect.y = finite_or_zero(rect.y);
    rect.width = nonnegative_dimension(rect.width);
    rect.height = nonnegative_dimension(rect.height);
    return rect;
}

} // namespace detail

// A rectangle is empty when either clamped dimension is zero or invalid.
[[nodiscard]] inline bool empty(Rect rect) noexcept {
    rect = detail::normalized(rect);
    return rect.width == 0.0F || rect.height == 0.0F;
}

// Uses half-open bounds: the left/top edges are included and right/bottom
// edges are excluded. Invalid points and empty rectangles never contain a point.
[[nodiscard]] inline bool contains(Rect rect, Point point) noexcept {
    rect = detail::normalized(rect);
    point.x = detail::finite_or_zero(point.x);
    point.y = detail::finite_or_zero(point.y);
    return !empty(rect) && point.x >= rect.x && point.y >= rect.y &&
           point.x < rect.x + rect.width && point.y < rect.y + rect.height;
}

// Returns the overlap of two rectangles. Disjoint or empty inputs produce a
// zero-sized rectangle at the clamped maximum of their origins.
[[nodiscard]] inline Rect intersect(Rect lhs, Rect rhs) noexcept {
    lhs = detail::normalized(lhs);
    rhs = detail::normalized(rhs);
    const float left = std::max(lhs.x, rhs.x);
    const float top = std::max(lhs.y, rhs.y);
    const float right = std::min(lhs.x + lhs.width, rhs.x + rhs.width);
    const float bottom = std::min(lhs.y + lhs.height, rhs.y + rhs.height);
    return {left, top, std::max(0.0F, right - left), std::max(0.0F, bottom - top)};
}

// Returns the smallest rectangle enclosing both inputs. Empty rectangles are
// ignored when the other input is non-empty; two empty inputs yield an empty
// rectangle at the first normalized origin.
[[nodiscard]] inline Rect unite(Rect lhs, Rect rhs) noexcept {
    lhs = detail::normalized(lhs);
    rhs = detail::normalized(rhs);
    const bool lhs_empty = empty(lhs);
    const bool rhs_empty = empty(rhs);
    if (lhs_empty && rhs_empty) {
        return {lhs.x, lhs.y, 0.0F, 0.0F};
    }
    if (lhs_empty) return rhs;
    if (rhs_empty) return lhs;

    const float left = std::min(lhs.x, rhs.x);
    const float top = std::min(lhs.y, rhs.y);
    const float right = std::max(lhs.x + lhs.width, rhs.x + rhs.width);
    const float bottom = std::max(lhs.y + lhs.height, rhs.y + rhs.height);
    return {left, top, right - left, bottom - top};
}

// Shrinks a rectangle by its edge insets. Negative or non-finite inset values
// act as zero. If insets consume an axis, that dimension is clamped to zero and
// the origin is placed at the corresponding inset edge.
[[nodiscard]] inline Rect inset(Rect rect, Insets insets) noexcept {
    rect = detail::normalized(rect);
    const float top = detail::nonnegative_dimension(insets.top);
    const float right = detail::nonnegative_dimension(insets.right);
    const float bottom = detail::nonnegative_dimension(insets.bottom);
    const float left = detail::nonnegative_dimension(insets.left);
    const float width = std::max(0.0F, rect.width - left - right);
    const float height = std::max(0.0F, rect.height - top - bottom);
    return {rect.x + left, rect.y + top, width, height};
}

// Moves a rectangle by a finite translation. Invalid translation components
// act as zero; the resulting origin is clamped to zero if arithmetic overflows.
[[nodiscard]] inline Rect translated(Rect rect, Point offset) noexcept {
    rect = detail::normalized(rect);
    const float dx = detail::finite_or_zero(offset.x);
    const float dy = detail::finite_or_zero(offset.y);
    rect.x = detail::finite_or_zero(rect.x + dx);
    rect.y = detail::finite_or_zero(rect.y + dy);
    return rect;
}

inline bool Rect::contains(double px,double py) const noexcept {
    const auto x=static_cast<float>(px), y=static_cast<float>(py);
    return std::isfinite(x) && std::isfinite(y) && cx::gpui::contains(*this,{x,y});
}

} // namespace cx::gpui
