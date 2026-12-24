#include "../support/cx/gpui/renderer.hpp"

#include <X11/Xlib.h>
#include <X11/Xft/Xft.h>

#include <iostream>
#include <string>
#include <vector>

int main() {
    using namespace cx::gpui;
    // Probe the local display and font before opening the owned GPUI window.
    Display* display = XOpenDisplay(nullptr);
    if (!display) return 77;
    XftFont* font = XftFontOpen(display, DefaultScreen(display), XFT_FAMILY, XftTypeString, "sans",
                                XFT_PIXEL_SIZE, XftTypeDouble, 20.0, nullptr);
    if (!font) { XCloseDisplay(display); return 77; }
    XftFontClose(display, font);
    XCloseDisplay(display);

    std::string error;
    WindowOptions window_options;
    window_options.title = "GPUI Xft text";
    window_options.width = 400;
    window_options.height = 220;
    auto window = Window::open(window_options, error);
    if (!window) { std::cerr << error << '\n'; return 1; }
    auto renderer = Renderer::open(window->native(), error);
    if (!renderer) { std::cerr << error << '\n'; return 1; }
    ImageStore images;
    Scene scene;
    if (!scene.text({{12, 28}, "ASCII text", {20, 30, 40, 255}, 20}) ||
        !scene.push_clip({12, 40, 250, 60}) ||
        !scene.push_clip({20, 45, 115, 42}) ||
        !scene.text({{20, 72}, "caf\xc3\xa9 \xe6\x97\xa5\xe6\x9c\xac", {40, 80, 180, 220}, 22}) ||
        !scene.pop_clip() || !scene.pop_clip() ||
        !scene.text({{12, 130}, "Outside clip", {30, 30, 30, 255}, 16})) return 1;
    RenderOptions options;
    options.scale = 1.25f;
    if (!renderer->render(scene, images, {320, 176}, options, error)) {
        std::cerr << error << '\n'; return 1;
    }
    Scene invalid;
    if (!invalid.text({{0, 20}, std::string("\xc0\xaf", 2), {0, 0, 0, 255}, 16})) return 1;
    if (renderer->render(invalid, images, {320, 176}, options, error) || error.empty()) {
        std::cerr << "Expected an invalid UTF-8 error\n"; return 1;
    }
    std::vector<WindowEvent> events;
    if (!window->poll(events, error)) { std::cerr << error << '\n'; return 1; }
    renderer.reset();
    window->close();
    return 0;
}
