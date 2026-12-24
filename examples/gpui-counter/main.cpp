#include "cx/gpui/renderer.hpp"
#include "cx/gpui/window.hpp"

#include <algorithm>
#include <string>
#include <vector>

int main() {
    using namespace cx::gpui;

    std::string error;
    WindowOptions window_options;
    window_options.title = "GPUI Counter";
    window_options.width = 480;
    window_options.height = 320;
    auto window = Window::open(window_options, error);
    if (!window) return 1;

    auto renderer = Renderer::open(window->native(), error);
    if (!renderer) return 1;

    Size size{480.0F, 320.0F};
    float scale = 1.0F;
    int count = 0;
    bool dirty = true;
    std::vector<WindowEvent> events;

    while (!window->closed()) {
        if (!window->poll(events, error)) return 1;
        for (const auto& event : events) {
            switch (event.kind) {
            case WindowEventKind::close:
                window->close();
                break;
            case WindowEventKind::resize:
                size = {static_cast<float>(event.width), static_cast<float>(event.height)};
                dirty = true;
                break;
            case WindowEventKind::dpi:
                scale = event.scale > 0.0F ? event.scale : 1.0F;
                dirty = true;
                break;
            case WindowEventKind::redraw:
                dirty = true;
                break;
            case WindowEventKind::mouse_down: {
                const float button_width = 100.0F;
                const float y = size.height * 0.58F;
                const float left = (size.width - 220.0F) * 0.5F;
                if (event.code == 1 && event.y >= y && event.y < y + 48.0F) {
                    if (event.x >= left && event.x < left + button_width) --count;
                    else if (event.x >= left + 120.0F && event.x < left + 220.0F) ++count;
                    dirty = true;
                }
                break;
            }
            default:
                break;
            }
        }

        if (!dirty || window->closed()) continue;
        Scene scene;
        (void)scene.rect({{0, 0, size.width, size.height}, {245, 247, 250, 255}, 0});
        (void)scene.text({{24, 28}, "GPUI Counter", {28, 38, 55, 255}, 24});
        (void)scene.text({{24, 82}, "Count: " + std::to_string(count), {35, 45, 60, 255}, 32});
        const float left = (size.width - 220.0F) * 0.5F;
        const float y = size.height * 0.58F;
        (void)scene.rect({{left, y, 100, 48}, {68, 92, 125, 255}, 8});
        (void)scene.text({{left + 30, y + 15}, "- 1", {255, 255, 255, 255}, 18});
        (void)scene.rect({{left + 120, y, 100, 48}, {35, 112, 190, 255}, 8});
        (void)scene.text({{left + 150, y + 15}, "+ 1", {255, 255, 255, 255}, 18});
        (void)scene.text({{24, size.height - 32}, "Click a button to change the count", {90, 100, 115, 255}, 14});
        RenderOptions options;
        options.background = {245, 247, 250, 255};
        options.scale = scale;
        if (!renderer->render(scene, ImageStore{}, size, options, error)) return 1;
        dirty = false;
    }
    return 0;
}
