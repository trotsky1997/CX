// SPDX-License-Identifier: Apache-2.0
#include <cx/gpui/asset_pack.hpp>
#include "resource_view.hpp"
#include <cx/gpui/renderer.hpp>
#include <cx/gpui/window.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    using namespace cx::gpui;
    if (argc > 3) {
        std::cerr << "Usage: cx-gpui-native-resources [theme.json] [--headless]\n";
        return 1;
    }
    const bool headless = argc > 1 && std::string_view(argv[argc - 1]) == "--headless";
    if (argc == 3 && !headless) {
        std::cerr << "The final argument must be --headless.\n";
        return 1;
    }
    const auto theme_path = argc > 1 && std::string_view(argv[1]) != "--headless"
        ? std::filesystem::path(argv[1])
        : std::filesystem::absolute(argv[0]).parent_path()/"resources/themes/default.json";
    std::ifstream input(theme_path, std::ios::binary);
    if (!input) {
        std::cerr << "Cannot open theme resource: " << theme_path.string() << '\n';
        return 1;
    }
    std::string bytes(64 * 1024, '\0');
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    const auto copied = input.gcount();
    if (input.bad() || (!input.eof() && input.peek() != std::char_traits<char>::eof())) return 1;
    bytes.resize(static_cast<std::size_t>(copied));
    AssetPack pack(64 * 1024);
    if (!pack.add_text("theme.json", bytes)) return 1;
    auto persisted = pack.write();
    auto owned = AssetPack::read(persisted);
    if (!owned) {
        std::cerr << "Theme asset pack could not be loaded.\n";
        return 1;
    }
    auto loaded = load_theme(*owned);
    if (!loaded) { std::cerr << loaded.error << '\n'; return 1; }
    const auto& theme = *loaded.theme;

    Size size{480, 220};
    if (headless) {
        const auto scene = examples::native_resource_scene(theme, size);
        std::cout << examples::native_resource_title << ": " << scene.commands().size() << " scene commands\n";
        return 0;
    }
    std::string error;
    WindowOptions options;
    options.title = std::string(examples::native_resource_title);
    options.width = 480;
    options.height = 220;
    auto window = Window::open(options, error);
    if (!window) { std::cerr << error << '\n'; return 1; }
    auto renderer = Renderer::open(window->native(), error);
    if (!renderer) { std::cerr << error << '\n'; return 1; }
    RenderOptions render_options;
    render_options.background = theme.colors.window;
    std::vector<WindowEvent> events;
    bool dirty = true;
    while (!window->closed()) {
        if (!window->poll(events, error)) { std::cerr << error << '\n'; return 1; }
        for (const auto& event : events) {
            if (event.kind == WindowEventKind::close) window->close();
            else if (event.kind == WindowEventKind::resize) {
                size = {static_cast<float>(event.width), static_cast<float>(event.height)};
                dirty = true;
            } else if (event.kind == WindowEventKind::redraw) dirty = true;
            else if (event.kind == WindowEventKind::dpi) {
                render_options.scale = event.scale;
                dirty = true;
            }
        }
        if (!dirty || window->closed()) continue;
        auto scene = examples::native_resource_scene(theme, size);
        if (!renderer->render(scene, ImageStore{}, size, render_options, error)) {
            std::cerr << error << '\n'; return 1;
        }
        dirty = false;
    }
    return 0;
}
