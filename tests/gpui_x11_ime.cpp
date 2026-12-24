#include "../support/cx/gpui/window.hpp"

#include <cstdlib>
#include <string>
#include <vector>

// Source-only display contract fixture. Returns 77 when no X display is available.
int gpui_x11_ime_fixture() {
    using namespace cx::gpui;
    std::string error;
    auto window = Window::open(WindowOptions{}, error);
    if (!window) return 77;
    std::vector<WindowEvent> events;
    if (!window->poll(events, error)) return 1;
    for (const auto& event : events) {
        if ((event.kind == WindowEventKind::ime_start || event.kind == WindowEventKind::ime_update ||
             event.kind == WindowEventKind::ime_cancel) && event.text_cursor > event.text.size()) return 1;
    }
    window->close();
    return window->closed() ? 0 : 1;
}
