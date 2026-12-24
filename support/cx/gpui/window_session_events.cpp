// SPDX-License-Identifier: Apache-2.0
#include "window_session.hpp"
#include <cmath>
namespace cx::gpui {
WindowSessionEvents::WindowSessionEvents(NativeKeySet keys):adapter_(keys) {}
void WindowSessionEvents::reset(std::uint32_t width,std::uint32_t height) {
    adapter_.reset(); size_={static_cast<float>(width),static_cast<float>(height)};
    scale_=1; focused_=false; closed_=false;
}
std::optional<InputEvent> WindowSessionEvents::consume(const WindowEvent& event) {
    if(closed_) return {};
    switch(event.kind) {
    case WindowEventKind::close: closed_=true; focused_=false; adapter_.reset(); return {};
    case WindowEventKind::resize:
    case WindowEventKind::dpi:
        size_={static_cast<float>(event.width),static_cast<float>(event.height)};
        if(std::isfinite(event.scale) && event.scale>0) scale_=event.scale;
        return {};
    case WindowEventKind::focus: focused_=true; return {};
    case WindowEventKind::blur: focused_=false; adapter_.reset(); return {};
    default: return adapter_.translate(event);
    }
}
}
