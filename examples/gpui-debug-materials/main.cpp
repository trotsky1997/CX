// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_gpui_material_view.hpp"
#include "cx/gpui/renderer.hpp"
#include "cx/gpui/window.hpp"
#include "cx/gpui/platform_events.hpp"
#include "cx/gpui/image.hpp"
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    using namespace cx;
    using namespace cx::gpui;
    using namespace cx::debug::gpui_material_view;
    if (argc < 3 || argc > 4) {
        std::cerr << "usage: cxdbg-gpui-materials <workspace-root> <program-relative-path> [symbols-relative-path]\n";
        return 2;
    }
    const Path root = fs::absolute(path(argv[1]));
    const auto materials = debug::load_debug_materials(root, path(argv[2]), argc == 4 ? std::optional<Path>(path(argv[3])) : std::nullopt);
    Dispatcher dispatcher(64);
    View<Viewer> view(std::in_place, materials);
    view.update([&](Viewer& model) {
        model.set_dispatch([&](const Action& action) {
            return dispatcher.post([&view, action] { (void)view.dispatch_action(action); });
        });
    });
    view.bind_keys(material_key_bindings());
    std::string error;
    WindowOptions wo; wo.title = "CXDBG Offline Debug Materials"; wo.width = 900; wo.height = 520;
    auto window = Window::open(wo, error); if (!window) { std::cerr << error << '\n'; return 1; }
    auto renderer = Renderer::open(window->native(), error); if (!renderer) { std::cerr << error << '\n'; return 1; }
    view.on_invalidate([&] { window->request_redraw(); });
#ifdef _WIN32
    PlatformEventAdapter adapter(NativeKeySet::win32);
#else
    PlatformEventAdapter adapter(NativeKeySet::x11);
#endif
    Size size{900, 520}; float scale = 1; bool dirty = true, focused = false; std::vector<WindowEvent> events;
    while (!window->closed()) {
        if (!window->poll(events, error)) { std::cerr << error << '\n'; return 1; }
        for (const auto& e : events) {
            if (e.kind == WindowEventKind::close) window->close();
            else if (e.kind == WindowEventKind::resize) { size = {static_cast<float>(e.width), static_cast<float>(e.height)}; dirty = true; }
            else if (e.kind == WindowEventKind::dpi) { scale = e.scale > 0 ? e.scale : 1; dirty = true; }
            else if (e.kind == WindowEventKind::redraw) dirty = true;
            else if (e.kind == WindowEventKind::blur) { view.blur(); view.cancel_pointer(); dirty = true; }
            if (auto input = adapter.translate(e)) {
                try { (void)view.dispatch(*input); }
                catch (const std::exception& exception) { std::cerr << exception.what() << '\n'; return 1; }
            }
        }
        if (window->closed()) break;
        (void)dispatcher.run_pending(64);
        if ((!dirty && !view.needs_frame()) || size.width <= 0 || size.height <= 0) continue;
        Scene scene;
        if (!view.draw(scene, {0, 0, size.width, size.height}, error)) { std::cerr << error << '\n'; return 1; }
        if (!focused) focused = view.focus("materials");
        RenderOptions options; options.background = {246,248,251,255}; options.scale = scale;
        if (!renderer->render(scene, ImageStore{}, size, options, error)) { std::cerr << error << '\n'; return 1; }
        dirty = false;
    }
    return 0;
}
