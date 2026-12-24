// SPDX-License-Identifier: Apache-2.0
#include "cx/gpui/slider.hpp"
#include "cx/gpui/window.hpp"
#include "cx/gpui/renderer.hpp"
#include "cx/gpui/image.hpp"
#include "cx/gpui/platform_events.hpp"
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

namespace {
using namespace cx::gpui;
struct Volume {
    Slider volume{{0, 100, 5}, 25};
    std::string changed = "Use the track, drag the thumb, or focus and press arrows/Home/End.";
    Element render(Context<Volume>& context) {
        auto root = div(); root.id("window").size_full().flex_col().items_start().p(24).gap(12).bg(rgb(0x171d28));
        root.child(text("Volume").id("label").text_color(rgb(0xeaf0ff)).text_size(18));
        root.child(volume.render(context, "volume", [](Volume& model, double) { model.changed = "Value changed through the shared control state."; }));
        root.child(text("Value: " + volume.state()->value_text()).id("value").text_color(rgb(0xeaf0ff)));
        root.child(text(changed).id("status").text_color(rgb(0xaab8ce)).text_size(12));
        return root;
    }
};
}
int main() {
    using namespace cx::gpui;
    std::string error;
    auto window = Window::open(WindowOptions{"CX declarative slider", 680, 260, true}, error);
    if (!window) { std::cerr << error << '\n'; return 1; }
    auto renderer = Renderer::open(window->native(), error);
    if (!renderer) { std::cerr << error << '\n'; return 1; }
    View<Volume> view(std::in_place); view.on_invalidate([&] { window->request_redraw(); });
#ifdef _WIN32
    PlatformEventAdapter adapter(NativeKeySet::win32);
#else
    PlatformEventAdapter adapter(NativeKeySet::x11);
#endif
    ImageStore images; Size size{680, 260}; bool redraw = true, focused = false;
    while (!window->closed()) {
        std::vector<WindowEvent> events;
        if (!window->poll(events, error)) { std::cerr << error << '\n'; return 1; }
        for (const auto& event : events) {
            if (event.kind == WindowEventKind::close) { window->close(); break; }
            if (event.kind == WindowEventKind::resize) { size = {float(event.width), float(event.height)}; redraw = true; }
            if (event.kind == WindowEventKind::redraw || event.kind == WindowEventKind::dpi) redraw = true;
            if (event.kind == WindowEventKind::blur) { view.cancel_pointer(); redraw = true; }
            if (auto input = adapter.translate(event)) {
                try { (void)view.dispatch(*input); }
                catch (const std::exception& exception) { std::cerr << exception.what() << '\n'; return 1; }
            }
        }
        if (window->closed()) break;
        if (size.width > 0 && size.height > 0 && (redraw || view.needs_frame())) {
            Scene scene;
            if (!view.draw(scene, {0, 0, size.width, size.height}, error)) { std::cerr << error << '\n'; return 1; }
            if (!focused) focused = view.focus("volume");
            if (!renderer->render(scene, images, size, RenderOptions{rgb(0x171d28), 1}, error)) { std::cerr << error << '\n'; return 1; }
            redraw = false;
        }
        if (events.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    return 0;
}
