#include "window_geometry_state.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace cx::gpui {
namespace {

bool valid_rect(Rect r) noexcept {
    return std::isfinite(r.x) && std::isfinite(r.y) &&
           std::isfinite(r.width) && std::isfinite(r.height) &&
           r.width > 0.0F && r.height > 0.0F &&
           std::isfinite(r.x + r.width) && std::isfinite(r.y + r.height);
}

std::optional<Rect> usable_area(const DisplayGeometry& display) noexcept {
    if (!valid_rect(display.bounds) || !std::isfinite(display.scale) ||
        display.scale <= 0.0F) return std::nullopt;
    // An omitted work area means the full display is available.
    const Rect area = display.work_area;
    if (area.x == 0.0F && area.y == 0.0F &&
        area.width == 0.0F && area.height == 0.0F) return display.bounds;
    if (!valid_rect(area)) return std::nullopt;
    const Rect clipped = intersect(display.bounds, area);
    return valid_rect(clipped) ? std::optional<Rect>{clipped} : std::nullopt;
}

double overlap_area(Rect a, Rect b) noexcept {
    const double left = std::max(double(a.x), double(b.x));
    const double top = std::max(double(a.y), double(b.y));
    const double right = std::min(double(a.x) + a.width, double(b.x) + b.width);
    const double bottom = std::min(double(a.y) + a.height, double(b.y) + b.height);
    return std::max(0.0, right - left) * std::max(0.0, bottom - top);
}

double distance_squared(Rect window, Rect area) noexcept {
    const double x = double(window.x) + double(window.width) / 2.0;
    const double y = double(window.y) + double(window.height) / 2.0;
    const double dx = x - std::clamp(x, double(area.x), double(area.x) + area.width);
    const double dy = y - std::clamp(y, double(area.y), double(area.y) + area.height);
    return dx * dx + dy * dy;
}

Rect fit_to_area(Rect r, Rect area) noexcept {
    r.width = std::min(r.width, area.width);
    r.height = std::min(r.height, area.height);
    const double rightmost = double(area.x) + area.width - r.width;
    const double bottommost = double(area.y) + area.height - r.height;
    r.x = static_cast<float>(std::clamp(double(r.x), double(area.x), rightmost));
    r.y = static_cast<float>(std::clamp(double(r.y), double(area.y), bottommost));
    return r;
}

} // namespace

std::optional<WindowPlacement> fit_window_rect(
    Rect rect, const std::vector<DisplayGeometry>& displays) noexcept {
    if (!valid_rect(rect)) return std::nullopt;
    std::optional<WindowPlacement> result;
    double best_overlap = -1.0;
    double best_distance = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < displays.size(); ++i) {
        const auto area = usable_area(displays[i]);
        if (!area) continue;
        const double overlap = overlap_area(rect, *area);
        const double distance = distance_squared(rect, *area);
        if (overlap > best_overlap ||
            (overlap == 0.0 && best_overlap == 0.0 && distance < best_distance)) {
            result = WindowPlacement{fit_to_area(rect, *area), i, displays[i].scale};
            best_overlap = overlap;
            best_distance = distance;
        }
    }
    return result;
}

WindowGeometryState::WindowGeometryState(Rect initial) noexcept {
    if (valid_rect(initial)) current_ = restore_ = initial;
}

bool WindowGeometryState::record_rect(Rect rect) noexcept {
    if (!valid_rect(rect)) return false;
    current_ = rect;
    if (!maximized_) restore_ = rect;
    return true;
}

std::optional<WindowPlacement> WindowGeometryState::fit_restore(
    const std::vector<DisplayGeometry>& displays) noexcept {
    if (!restore_) return std::nullopt;
    const auto placement = fit_window_rect(*restore_, displays);
    if (placement) {
        restore_ = placement->rect;
        if (!maximized_) current_ = restore_;
    }
    return placement;
}

std::optional<WindowPlacement> WindowGeometryState::maximize(
    const std::vector<DisplayGeometry>& displays) noexcept {
    if (!current_) return std::nullopt;
    const auto placement = fit_window_rect(*current_, displays);
    if (!placement) return std::nullopt;
    const auto area = usable_area(displays[placement->display_index]);
    if (!area) return std::nullopt;
    if (!maximized_) restore_ = current_;
    current_ = *area;
    maximized_ = true;
    return WindowPlacement{*area, placement->display_index, placement->scale};
}

std::optional<WindowPlacement> WindowGeometryState::restore(
    const std::vector<DisplayGeometry>& displays) noexcept {
    if (!restore_) return std::nullopt;
    const auto placement = fit_window_rect(*restore_, displays);
    if (!placement) return std::nullopt;
    current_ = restore_ = placement->rect;
    maximized_ = false;
    return placement;
}

} // namespace cx::gpui
