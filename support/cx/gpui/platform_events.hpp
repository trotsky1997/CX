#pragma once

#include "input.hpp"
#include "window.hpp"
#include "window_wheel.hpp"

#include <cmath>
#include <cstdint>
#include <optional>
#include <unordered_set>
#include <utility>

namespace cx::gpui {

enum class NativeKeySet { win32, x11 };

// Converts events from the supplied Window only. Resize, DPI, focus and other
// application-level events are not emitted as InputEvent values.
class PlatformEventAdapter {
public:
    explicit PlatformEventAdapter(NativeKeySet key_set,float wheel_pixels_per_step=48.0F) noexcept
        :key_set_(key_set),wheel_pixels_(std::isfinite(wheel_pixels_per_step) && wheel_pixels_per_step>0?
                                       wheel_pixels_per_step:48.0F) {}

    [[nodiscard]] float wheel_pixels_per_step() const noexcept { return wheel_pixels_; }

    [[nodiscard]] std::optional<InputEvent> translate(const WindowEvent& event) {
        if (event.kind == WindowEventKind::blur) {
            reset();
            return std::nullopt;
        }

        switch (event.kind) {
        case WindowEventKind::mouse_move:
            pointer_inside_ = true;
            return PointerEvent{PointerEvent::Kind::move, {event.x, event.y}};
        case WindowEventKind::mouse_down:
            pointer_inside_ = true;
            return PointerEvent{PointerEvent::Kind::down, {event.x, event.y}, mouse_button(event.code)};
        case WindowEventKind::mouse_up:
            pointer_inside_ = true;
            return PointerEvent{PointerEvent::Kind::up, {event.x, event.y}, mouse_button(event.code)};
        case WindowEventKind::wheel: {
            const auto amount=event.delta*wheel_pixels_;
            if(!std::isfinite(event.x) || !std::isfinite(event.y) ||
               !std::isfinite(amount) || amount==0) return std::nullopt;
            pointer_inside_ = true;
            return PointerEvent{PointerEvent::Kind::wheel, {event.x, event.y}, MouseButton::none,
                                event.wheel_axis==WindowWheelAxis::horizontal?amount:0.0F,
                                event.wheel_axis==WindowWheelAxis::vertical?amount:0.0F};
        }
        case WindowEventKind::key_down:
        case WindowEventKind::key_up: {
            const bool pressed = event.kind == WindowEventKind::key_down;
            const Key key = map_key(event.code);
            if (is_modifier(event.code)) {
                if (pressed) down_modifiers_.insert(event.code);
                else down_modifiers_.erase(event.code);
            }
            const bool repeat = pressed && key != Key::unknown && down_keys_.contains(event.code);
            if (pressed) down_keys_.insert(event.code);
            else down_keys_.erase(event.code);
            return KeyEvent{key, pressed, modifiers(), repeat};
        }
        case WindowEventKind::text:
            // Shortcut keystrokes may also produce a native text event.
            // Preserve AltGr (Control+Alt) text while keeping Ctrl/Super
            // commands such as Find from inserting their key into an editor.
            if(!event.ime_committed &&
               (modifiers()&(static_cast<std::uint8_t>(Modifier::control)|Modifier::super)) &&
               !(modifiers()&static_cast<std::uint8_t>(Modifier::alt))) return std::nullopt;
            if(event.ime_committed) {
                CompositionEvent commit{CompositionEvent::Kind::commit,event.text,event.text_cursor};
                commit.continuation=composition_active_; composition_active_=false;
                return commit;
            }
            return TextEvent{event.text};
        case WindowEventKind::ime_start:
            composition_active_=true;
            return CompositionEvent{CompositionEvent::Kind::start};
        case WindowEventKind::ime_update:
            return CompositionEvent{CompositionEvent::Kind::update,event.text,event.text_cursor};
        case WindowEventKind::ime_cancel:
            composition_active_=false;
            return CompositionEvent{CompositionEvent::Kind::cancel};
        default:
            return std::nullopt;
        }
    }

    void reset() noexcept {
        down_modifiers_.clear();
        down_keys_.clear();
        pointer_inside_ = false;
        composition_active_=false;
    }

private:
    [[nodiscard]] static MouseButton mouse_button(int code) noexcept {
        switch (code) {
        case 1: return MouseButton::left;
        case 2: return MouseButton::middle;
        case 3: return MouseButton::right;
        default: return MouseButton::none;
        }
    }

    [[nodiscard]] bool is_modifier(int code) const noexcept {
        if (key_set_ == NativeKeySet::win32)
            return code == 0x10 || code == 0x11 || code == 0x12;
        return code == 0xffe1 || code == 0xffe2 || code == 0xffe3 || code == 0xffe4 ||
               code == 0xffe7 || code == 0xffe8 || code == 0xffe9 || code == 0xffea ||
               code == 0xffe5 || code == 0xffe6;
    }

    [[nodiscard]] std::uint8_t modifiers() const noexcept {
        std::uint8_t result = 0;
        for (int code : down_modifiers_) {
            if (key_set_ == NativeKeySet::win32) {
                if (code == 0x10) result |= static_cast<std::uint8_t>(Modifier::shift);
                else if (code == 0x11) result |= static_cast<std::uint8_t>(Modifier::control);
                else if (code == 0x12) result |= static_cast<std::uint8_t>(Modifier::alt);
            } else {
                if (code == 0xffe1 || code == 0xffe2) result |= static_cast<std::uint8_t>(Modifier::shift);
                else if (code == 0xffe3 || code == 0xffe4) result |= static_cast<std::uint8_t>(Modifier::control);
                else if (code == 0xffe9 || code == 0xffea) result |= static_cast<std::uint8_t>(Modifier::alt);
                else if (code == 0xffe7 || code == 0xffe8) result |= static_cast<std::uint8_t>(Modifier::super);
            }
        }
        return result;
    }

    [[nodiscard]] Key map_key(int code) const noexcept {
        if (key_set_ == NativeKeySet::win32) {
            switch (code) {
            case 0x09: return Key::tab; case 0x0d: return Key::enter;
            case 0x1b: return Key::escape; case 0x20: return Key::space;
            case 0x25: return Key::left; case 0x26: return Key::up;
            case 0x27: return Key::right; case 0x28: return Key::down;
            case 0x24: return Key::home; case 0x23: return Key::end;
            case 0x08: return Key::backspace; case 0x2e: return Key::delete_key;
            case 0x74: return Key::f5; case 0x75: return Key::f6;
            case 'A': return Key::a; case 'C': return Key::c; case 'V': return Key::v;
            case 'X': return Key::x; case 'Z': return Key::z; case 'Y': return Key::y; case 'F': return Key::f; case 'G': return Key::g;
            default: return Key::unknown;
            }
        }
        switch (code) {
        case 0xff09: return Key::tab; case 0xff0d: return Key::enter;
        case 0xff1b: return Key::escape; case 0x20: return Key::space;
        case 0xff51: return Key::left; case 0xff52: return Key::up;
        case 0xff53: return Key::right; case 0xff54: return Key::down;
        case 0xff50: return Key::home; case 0xff57: return Key::end;
        case 0xff08: return Key::backspace; case 0xffff: return Key::delete_key;
        case 0xffc2: return Key::f5; case 0xffc3: return Key::f6;
        case 'a': case 'A': return Key::a; case 'c': case 'C': return Key::c;
        case 'v': case 'V': return Key::v; case 'x': case 'X': return Key::x;
        case 'z': case 'Z': return Key::z; case 'y': case 'Y': return Key::y; case 'f': case 'F': return Key::f; case 'g': case 'G': return Key::g;
        default: return Key::unknown;
        }
    }

    NativeKeySet key_set_;
    float wheel_pixels_;
    std::unordered_set<int> down_modifiers_;
    std::unordered_set<int> down_keys_;
    bool pointer_inside_{};
    bool composition_active_{};
};

} // namespace cx::gpui
