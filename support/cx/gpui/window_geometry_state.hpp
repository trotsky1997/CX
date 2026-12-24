#pragma once

#include "geometry.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace cx::gpui {

// Bounds and work_area use the same desktop logical-pixel coordinates as
// window rectangles. Scale is the number of physical pixels per logical pixel.
struct DisplayGeometry {
    Rect bounds{};
    Rect work_area{};
    float scale{1.0F};
};

struct WindowPlacement {
    Rect rect{};
    std::size_t display_index{};
    float scale{1.0F};
};

// Select the display with the greatest work-area overlap. If there is no
// overlap, select the nearest work area to the rectangle's center. Ties use
// input order. Invalid displays are ignored. The result is fitted to the
// selected work area, preserving size where possible. No valid display or
// an invalid window rectangle produces no placement.
[[nodiscard]] std::optional<WindowPlacement> fit_window_rect(
    Rect rect, const std::vector<DisplayGeometry>& displays) noexcept;

// Desktop geometry is supplied by the caller. A maximized window retains its
// last normal rectangle for restoration. All rectangles are logical pixels.
class WindowGeometryState {
public:
    // An invalid initial rectangle leaves the state without geometry.
    explicit WindowGeometryState(Rect initial = {}) noexcept;

    [[nodiscard]] bool maximized() const noexcept { return maximized_; }
    [[nodiscard]] std::optional<Rect> current_rect() const noexcept { return current_; }
    [[nodiscard]] std::optional<Rect> restore_rect() const noexcept { return restore_; }

    // Record a normal-mode move or resize. Invalid rectangles are ignored.
    // While maximized, this updates only the current rectangle.
    bool record_rect(Rect rect) noexcept;

    // Fit saved normal geometry to the current displays. If none are usable,
    // leave the state unchanged and return no placement.
    [[nodiscard]] std::optional<WindowPlacement> fit_restore(
        const std::vector<DisplayGeometry>& displays) noexcept;

    // Maximize on the selected display's work area. Repeated calls may move
    // the maximized window to another display without changing restore size.
    [[nodiscard]] std::optional<WindowPlacement> maximize(
        const std::vector<DisplayGeometry>& displays) noexcept;

    // Restore the saved normal rectangle, fitting it to the current displays.
    // Without a usable display the state remains unchanged.
    [[nodiscard]] std::optional<WindowPlacement> restore(
        const std::vector<DisplayGeometry>& displays) noexcept;

private:
    std::optional<Rect> current_;
    std::optional<Rect> restore_;
    bool maximized_{};
};

} // namespace cx::gpui
