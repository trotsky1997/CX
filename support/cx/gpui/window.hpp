#pragma once

#include <cstdint>
#include <cstddef>
#include "accessibility_actions.hpp"
#include <memory>
#include <string>
#include <vector>

namespace cx::gpui {

struct NativeWindow {
    void* display{};
    std::uintptr_t handle{};
};

struct WindowOptions {
    std::string title = "CX";
    std::uint32_t width = 800;
    std::uint32_t height = 600;
    bool resizable = true;
};

enum class WindowEventKind {
    close,
    resize,
    redraw,
    focus,
    blur,
    mouse_move,
    mouse_down,
    mouse_up,
    wheel,
    key_down,
    key_up,
    text,
    dpi,
    ime_start,
    ime_update,
    ime_cancel
};

enum class WindowWheelAxis { vertical, horizontal };

struct WindowEvent {
    WindowEventKind kind;
    std::uint32_t width{}, height{};
    float x{}, y{}, delta{}, scale{1};
    int code{};
    std::string text;
    std::size_t text_cursor{};
    bool ime_committed{};
    // Wheel delta is in signed steps: positive down or right. Fractional
    // steps are preserved; PlatformEventAdapter converts them to logical pixels.
    WindowWheelAxis wheel_axis{WindowWheelAxis::vertical};
};

// Window operations are confined to the UI thread that opens the window.
// poll() is nonblocking. Events returned by poll() own their data; text is UTF-8.
// Event coordinates and dimensions use logical client pixels. For mouse button
// events, code is 1 (left), 2 (middle), or 3 (right); key events use native codes.
class Window {
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    explicit Window(std::unique_ptr<Impl> impl);

public:
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    Window(Window&&) noexcept;
    Window& operator=(Window&&) noexcept;

    static std::unique_ptr<Window> open(const WindowOptions& options,
                                        std::string& error);

    bool poll(std::vector<WindowEvent>& events, std::string& error);
    NativeWindow native() const noexcept;
    // Windows connects/refreshes the same native AX root. Unsupported native
    // backends return false; no alternate platform service is installed.
    bool set_accessibility(const AccessibilityTree&, AccessibilityActionCallback);
    void clear_accessibility() noexcept;
    bool closed() const noexcept;
    void request_redraw();
    void close() noexcept;
};

} // namespace cx::gpui
