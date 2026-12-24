// SPDX-License-Identifier: Apache-2.0
#include "cx/gpui/command_palette_element.hpp"
#include "cx/gpui/window.hpp"
#include "cx/gpui/renderer.hpp"
#include "cx/gpui/image.hpp"
#include "cx/gpui/platform_events.hpp"
#include <chrono>
#include <iostream>
#include <thread>

namespace {
using namespace cx::gpui;
struct Add { static constexpr std::string_view action_name = "palette-demo.add"; int amount = 1; };
struct Reset { static constexpr std::string_view action_name = "palette-demo.reset"; };
struct Open { static constexpr std::string_view action_name = "palette-demo.open"; };
struct Counter {
    int count = 0;
    CommandPaletteElement palette{1, {
        {"increase", "Increase counter", Action::of(Add{1}), {}, "Counter"},
        {"ten", "Add ten", Action::of(Add{10}), {}, "Counter"},
        {"reset", "Reset counter", Action::of(Reset{}), "Ctrl+Backspace", "Counter"},
        {"disabled", "Unavailable example", Action::of(Add{1000}), {}, "Counter", false}}};
    Element render(Context<Counter>& context) {
        auto root = div(); root.id("window").size_full().flex_col().items_start().p(24).gap(12).bg(rgb(0x171d28)).text_color(rgb(0xecf0f8))
            .on_action<Add>(context.listener([](Counter& model, const Add& action, Context<Counter>& ctx) { model.count += action.amount; ctx.notify(); }))
            .on_action<Reset>(context.listener([](Counter& model, const Reset&, Context<Counter>& ctx) { model.count = 0; ctx.notify(); }))
            .on_action<Open>(context.listener([](Counter& model, const Open&, Context<Counter>& ctx) {
                if (model.palette.is_open()) model.palette.close(ctx); else model.palette.open(ctx, "commands", "open");
            }));
        root.child(text("Counter: " + std::to_string(count)).id("value").text_size(24));
        root.child(div().id("open").w(240).h(36).px(8).bg(rgb(0x304056)).rounded(4)
            .on_click(context.listener([](Counter& model, const ClickEvent&, Context<Counter>& ctx) { model.palette.open(ctx, "commands", "open"); }))
            .child(text("Commands (Ctrl+Enter)").id("open/label")));
        root.child(palette.render(context, "commands"));
        return root;
    }
};
}
int main() {
    using namespace cx::gpui;
    std::string error;
    auto window = Window::open(WindowOptions{"CX command palette", 680, 460, true}, error);
    if (!window) { std::cerr << error << '\n'; return 1; }
    auto renderer = Renderer::open(window->native(), error);
    if (!renderer) { std::cerr << error << '\n'; return 1; }
    Dispatcher dispatcher(64); View<Counter> view(std::in_place);
    view.on_invalidate([&] { window->request_redraw(); });
    view.update([&](Counter& model) {
        model.palette.set_dispatch([&](const Action& action) {
            return dispatcher.post([&view, action] { (void)view.dispatch_action(action); });
        });
    });
    view.bind_keys({{"ctrl-enter", Action::of(Open{})}, {"ctrl-backspace", Action::of(Reset{})}});
#ifdef _WIN32
    PlatformEventAdapter adapter(NativeKeySet::win32);
#else
    PlatformEventAdapter adapter(NativeKeySet::x11);
#endif
    ImageStore images; Size size{680, 460}; bool redraw = true, focused = false;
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
        // Run accepted Actions through the existing View router after input's
        // BusyGuard has returned; the palette never reenters View::dispatch.
        (void)dispatcher.run_pending(64);
        if (size.width > 0 && size.height > 0 && (redraw || view.needs_frame())) {
            Scene scene;
            if (!view.draw(scene, {0, 0, size.width, size.height}, error)) { std::cerr << error << '\n'; return 1; }
            if (!focused) focused = view.focus("open");
            if (!renderer->render(scene, images, size, RenderOptions{rgb(0x171d28), 1}, error)) { std::cerr << error << '\n'; return 1; }
            redraw = false;
        }
        if (events.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    return 0;
}
