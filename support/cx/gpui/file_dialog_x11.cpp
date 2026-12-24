#include "file_dialog.hpp"
#include "file_browser.hpp"
#include "renderer.hpp"
#include "text_edit.hpp"

#include <algorithm>
#include <chrono>
#include <thread>

namespace cx::gpui {
namespace {
FileDialogResult show(NativeWindow, const std::vector<FileDialogFilter>& filters, bool save) {
    FileBrowser::Options options;
    bool all_files = filters.empty();
    for (const auto& filter : filters) {
        if (filter.extensions.empty()) all_files = true;
        for (const auto& extension : filter.extensions) {
            if (extension == "*") all_files = true;
            else options.suffixes.push_back(extension);
        }
    }
    if (all_files) options.suffixes.clear();
    std::error_code ec;
    auto initial = std::filesystem::current_path(ec);
    if (ec) return {FileDialogStatus::failed, {}, ec.message()};
    FileBrowser browser(initial, std::move(options));
    if (!browser.error().empty()) return {FileDialogStatus::failed, {}, browser.error()};

    std::string error;
    auto window = Window::open({save ? "Save file" : "Open file", 760, 520, true}, error);
    if (!window) return {FileDialogStatus::failed, {}, error};
    auto renderer = Renderer::open(window->native(), error);
    if (!renderer) return {FileDialogStatus::failed, {}, error};
    TextEdit filename;
    std::size_t first = 0, selected = 0;
    float width = 760, height = 520, scale = 1;
    std::vector<WindowEvent> events;
    while (!window->closed()) {
        if (!window->poll(events, error)) return {FileDialogStatus::failed, {}, error};
        for (const auto& event : events) {
            if (event.kind == WindowEventKind::close ||
                (event.kind == WindowEventKind::key_down && event.code == 0xff1b))
                return {FileDialogStatus::cancelled, {}, {}};
            if (event.kind == WindowEventKind::resize || event.kind == WindowEventKind::dpi) {
                width = static_cast<float>(event.width);
                height = static_cast<float>(event.height);
                scale = event.scale;
            } else if (event.kind == WindowEventKind::text) (void)filename.replace_selection(event.text);
            else if (event.kind == WindowEventKind::key_down) {
                if (event.code == 0xff08) {
                    if (!filename.text().empty()) filename.backspace();
                    else if (browser.navigate_up()) first = selected = 0;
                } else if (event.code == 0xff52 && selected) --selected;
                else if (event.code == 0xff54 && selected + 1 < browser.entries().size()) ++selected;
                else if (event.code == 0xff0d) {
                    if (save && !filename.text().empty()) {
                        const auto name = std::filesystem::path(filename.text());
                        if (name.has_parent_path() || name == "." || name == "..") continue;
                        return {FileDialogStatus::selected, browser.current_directory() / name, {}};
                    }
                    if (selected < browser.entries().size()) {
                        const auto entry = browser.entries()[selected];
                        if (entry.is_directory && browser.navigate_to(entry.path)) first = selected = 0;
                        else if (!entry.is_directory && browser.select(entry.path))
                            return {FileDialogStatus::selected, entry.path, {}};
                    }
                }
            } else if (event.kind == WindowEventKind::wheel && !browser.entries().empty()) {
                if (event.delta < 0) selected = std::min(selected + 1, browser.entries().size() - 1);
                else if (selected) --selected;
            } else if (event.kind == WindowEventKind::mouse_down && event.code == 1) {
                if (event.y < 32 && browser.navigate_up()) {
                    first = selected = 0;
                    continue;
                }
                if (event.y >= 104) {
                    const auto row = first + static_cast<std::size_t>((event.y - 104) / 28);
                    if (row < browser.entries().size()) {
                        selected = row;
                        const auto entry = browser.entries()[row];
                        if (entry.is_directory && browser.navigate_to(entry.path)) {
                            first = selected = 0;
                        } else if (!entry.is_directory) {
                            (void)filename.set_text(entry.name);
                            (void)browser.select(entry.path);
                        }
                    }
                }
            }
        }
        events.clear();
        if (window->closed()) break;
        if (width <= 0 || height <= 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }
        const auto visible = static_cast<std::size_t>(std::max(0.0f, (height - 104) / 28));
        if (selected < first) first = selected;
        if (visible && selected >= first + visible) first = selected - visible + 1;
        Scene scene;
        scene.rect({{0, 0, width, height}, {244, 246, 248, 255}, 0});
        scene.text({{16, 8}, "Up  |  " + browser.current_directory().string(), {35, 40, 48, 255}, 15});
        scene.text({{16, 40}, "Name: " + filename.text(), {35, 40, 48, 255}, 15});
        scene.text({{16, 74}, "Enter to select  |  Escape to cancel", {90, 96, 104, 255}, 13});
        const auto end = std::min(browser.entries().size(), first + visible);
        for (std::size_t index = first; index < end; ++index) {
            const auto y = 104 + static_cast<float>(index - first) * 28;
            if (index == selected)
                scene.rect({{8, y, width - 16, 28}, {205, 220, 245, 255}, 3});
            const auto& entry = browser.entries()[index];
            scene.text({{18, y + 5}, (entry.is_directory ? "[dir] " : "") + entry.name, {30, 35, 42, 255}, 14});
        }
        if (!renderer->render(scene, ImageStore{}, {width, height}, {{244, 246, 248, 255}, scale}, error))
            return {FileDialogStatus::failed, {}, error};
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    return {FileDialogStatus::cancelled, {}, {}};
}
} // namespace

FileDialogResult open_file_dialog(NativeWindow owner, const std::vector<FileDialogFilter>& filters) {
    return show(owner, filters, false);
}
FileDialogResult save_file_dialog(NativeWindow owner, const std::vector<FileDialogFilter>& filters) {
    return show(owner, filters, true);
}
} // namespace cx::gpui
