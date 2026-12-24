#include "cx/gpui/debug_view.hpp"
#include "cx/gpui/renderer.hpp"
#include "cx/gpui/window.hpp"

#include <string>
#include <vector>

int main() {
    using namespace cx::gpui;
    using namespace cx::gpui::debug_view;

    // Explicit, presentation-only local fixture. No process is launched or controlled.
    Model model;
    model.select_local_session(42, true);
    model.set_state(SessionState::stopped);
    model.set_threads({{1, "main", true}, {2, "worker", false}});
    model.set_frame({"main", "src/demo.cpp", 27});
    model.append_output("Fixture ready: local session 42 is stopped.");
    model.append_output("Actions are queued locally for demonstration.");

    std::string error;
    WindowOptions window_options;
    window_options.title = "GPUI Debug View (local fixture)";
    window_options.width = 720;
    window_options.height = 480;
    auto window = Window::open(window_options, error);
    if (!window) return 1;
    auto renderer = Renderer::open(window->native(), error);
    if (!renderer) return 1;

    Size size{720.0F, 480.0F};
    float scale = 1.0F;
    bool dirty = true;
    std::vector<WindowEvent> events;
    while (!window->closed()) {
        if (!window->poll(events, error)) return 1;
        for (const auto& event : events) {
            if (event.kind == WindowEventKind::close) window->close();
            else if (event.kind == WindowEventKind::resize) {
                size = {static_cast<float>(event.width), static_cast<float>(event.height)};
                dirty = true;
            } else if (event.kind == WindowEventKind::dpi) {
                scale = event.scale > 0.0F ? event.scale : 1.0F;
                dirty = true;
            } else if (event.kind == WindowEventKind::redraw) dirty = true;
            else if (event.kind == WindowEventKind::mouse_down && event.code == 1) {
                if (event.y >= 115 && event.y < 155 && event.x >= 24 && event.x < 140)
                    model.request_continue();
                else if (event.y >= 115 && event.y < 155 && event.x >= 150 && event.x < 266)
                    model.request_pause();
                else if (event.y >= 115 && event.y < 155 && event.x >= 276 && event.x < 392)
                    model.request_terminate();
                else if (event.y >= 115 && event.y < 155 && event.x >= 402 && event.x < 518)
                    model.request_launch("fixture-program");
                dirty = true;
            }
        }
        if (!dirty || window->closed()) continue;

        Scene scene;
        (void)scene.rect({{0, 0, size.width, size.height}, {247, 248, 250, 255}, 0});
        (void)scene.text({{24, 20}, "Debug View — local fixture", {28, 38, 55, 255}, 24});
        (void)scene.text({{24, 56}, "Presentation model only; no process is launched or controlled.", {95, 105, 120, 255}, 14});
        const char* labels[] = {"Queue Continue", "Queue Pause", "Queue Stop", "Queue Launch"};
        const float xs[] = {24, 150, 276, 402};
        for (int i = 0; i < 4; ++i) {
            (void)scene.rect({{xs[i], 115, 116, 40}, {48, 105, 165, 255}, 6});
            (void)scene.text({{xs[i] + 8, 128}, labels[i], {255, 255, 255, 255}, 13});
        }
        (void)scene.text({{24, 178}, "Session: local fixture #42   State: stopped", {35, 45, 60, 255}, 17});
        (void)scene.text({{24, 210}, "Frame: main  |  src/demo.cpp:27", {55, 65, 80, 255}, 15});
        (void)scene.text({{24, 246}, "Threads: main (stopped), worker (running)", {55, 65, 80, 255}, 15});
        (void)scene.text({{24, 290}, "Output", {28, 38, 55, 255}, 17});
        float output_y = 320;
        for (const auto& line : model.output()) {
            (void)scene.text({{24, output_y}, line, {75, 85, 100, 255}, 14});
            output_y += 22;
        }
        (void)scene.text({{24, size.height - 32}, "Queued local actions: " + std::to_string(model.actions().size()), {95, 105, 120, 255}, 14});
        RenderOptions options;
        options.background = {247, 248, 250, 255};
        options.scale = scale;
        if (!renderer->render(scene, ImageStore{}, size, options, error)) return 1;
        dirty = false;
    }
    return 0;
}
