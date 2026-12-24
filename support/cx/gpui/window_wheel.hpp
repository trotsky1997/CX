#pragma once

#include "geometry.hpp"
#include "window.hpp"

#include <optional>

namespace cx::gpui {

// Native Win32 wheel delta uses 120 units per step. Its vertical positive
// direction is up; WM_MOUSEHWHEEL positive is right. Coordinates are already
// logical client coordinates when this function is called by Window.
[[nodiscard]] inline WindowEvent win32_wheel_event(int native_delta,Point position,bool horizontal=false) {
    WindowEvent event{WindowEventKind::wheel};
    event.x=position.x; event.y=position.y;
    event.delta=static_cast<float>(native_delta)/120.0F*(horizontal?1.0F:-1.0F);
    event.wheel_axis=horizontal?WindowWheelAxis::horizontal:WindowWheelAxis::vertical;
    return event;
}

// Core X11 wheel buttons are press/release pairs. Only presses scroll:
// 4/5 are up/down and 6/7 are left/right. Other buttons remain mouse input.
[[nodiscard]] inline std::optional<WindowEvent> x11_wheel_event(
    unsigned button,bool pressed,Point position) {
    if(!pressed || button<4 || button>7) return std::nullopt;
    WindowEvent event{WindowEventKind::wheel};
    event.x=position.x; event.y=position.y;
    event.wheel_axis=button<6?WindowWheelAxis::vertical:WindowWheelAxis::horizontal;
    event.delta=button==4 || button==6?-1.0F:1.0F;
    return event;
}

} // namespace cx::gpui
