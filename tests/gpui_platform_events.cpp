#include "cx/gpui/platform_events.hpp"

#include <cassert>
#include <string>
#include <variant>

using namespace cx::gpui;

static WindowEvent key(WindowEventKind kind, int code) {
    WindowEvent e{}; e.kind = kind; e.code = code; return e;
}

int main() {
    PlatformEventAdapter win(NativeKeySet::win32);
    auto e = win.translate(key(WindowEventKind::key_down, 0x09));
    assert(e && std::get<KeyEvent>(*e).key == Key::tab);
    e = win.translate(key(WindowEventKind::key_down, 0x10));
    assert(e && (std::get<KeyEvent>(*e).modifiers & static_cast<std::uint8_t>(Modifier::shift)));
    e = win.translate(key(WindowEventKind::key_down, 'A'));
    assert(e && std::get<KeyEvent>(*e).key == Key::a && std::get<KeyEvent>(*e).modifiers);
    e = win.translate(key(WindowEventKind::key_down, 'A'));
    assert(e && std::get<KeyEvent>(*e).repeat);
    e = win.translate(key(WindowEventKind::key_up, 0x10));
    assert(e && !(std::get<KeyEvent>(*e).modifiers & static_cast<std::uint8_t>(Modifier::shift)));
    (void)win.translate(key(WindowEventKind::key_down,0x11));
    e=win.translate(key(WindowEventKind::key_down,'F'));
    assert(e && std::get<KeyEvent>(*e).key==Key::f && (std::get<KeyEvent>(*e).modifiers&static_cast<std::uint8_t>(Modifier::control)));
    e=win.translate(key(WindowEventKind::key_down,'G'));
    assert(e && std::get<KeyEvent>(*e).key==Key::g);
    e=win.translate(key(WindowEventKind::key_down,0x74));
    assert(e && std::get<KeyEvent>(*e).key==Key::f5);
    e=win.translate(key(WindowEventKind::key_down,0x75));
    assert(e && std::get<KeyEvent>(*e).key==Key::f6);
    WindowEvent shortcut_text{}; shortcut_text.kind=WindowEventKind::text; shortcut_text.text="f";
    assert(!win.translate(shortcut_text));
    (void)win.translate(key(WindowEventKind::key_down,0x12));
    shortcut_text.text="\xc3\xa9";
    e=win.translate(shortcut_text);
    assert(e && std::get<TextEvent>(*e).utf8=="\xc3\xa9");
    (void)win.translate(key(WindowEventKind::key_up,0x12));
    (void)win.translate(key(WindowEventKind::key_up,0x11));

    WindowEvent mouse{}; mouse.kind = WindowEventKind::mouse_down; mouse.code = 3; mouse.x = 4; mouse.y = 5;
    e = win.translate(mouse);
    assert(e && std::get<PointerEvent>(*e).button == MouseButton::right);
    mouse.kind = WindowEventKind::wheel; mouse.delta = -2.0F;
    e = win.translate(mouse);
    assert(e && std::get<PointerEvent>(*e).wheel_y == -96.0F && std::get<PointerEvent>(*e).wheel_x==0);
    mouse.wheel_axis=WindowWheelAxis::horizontal;
    e=win.translate(mouse);
    assert(e && std::get<PointerEvent>(*e).wheel_x==-96.0F && std::get<PointerEvent>(*e).wheel_y==0);
    WindowEvent text{}; text.kind = WindowEventKind::text; text.text = "\xE2\x98\x83";
    e = win.translate(text);
    assert(e && std::get<TextEvent>(*e).utf8 == text.text);
    WindowEvent blur{}; blur.kind = WindowEventKind::blur;
    assert(!win.translate(blur));
    e = win.translate(key(WindowEventKind::key_down, 'A'));
    assert(e && std::get<KeyEvent>(*e).modifiers == 0 && !std::get<KeyEvent>(*e).repeat);

    PlatformEventAdapter x11(NativeKeySet::x11);
    e = x11.translate(key(WindowEventKind::key_down, 0xff52));
    assert(e && std::get<KeyEvent>(*e).key == Key::up);
    e = x11.translate(key(WindowEventKind::key_down, 0xffe3));
    assert(e && (std::get<KeyEvent>(*e).modifiers & static_cast<std::uint8_t>(Modifier::control)));
    e = x11.translate(key(WindowEventKind::key_down, 'z'));
    assert(e && std::get<KeyEvent>(*e).key == Key::z);
    e=x11.translate(key(WindowEventKind::key_down,'f'));
    assert(e && std::get<KeyEvent>(*e).key==Key::f && (std::get<KeyEvent>(*e).modifiers&static_cast<std::uint8_t>(Modifier::control)));
    shortcut_text.text="f"; assert(!x11.translate(shortcut_text));
    e=x11.translate(key(WindowEventKind::key_down,'g'));
    assert(e && std::get<KeyEvent>(*e).key==Key::g);
    e=x11.translate(key(WindowEventKind::key_down,0xffc2));
    assert(e && std::get<KeyEvent>(*e).key==Key::f5);
    e=x11.translate(key(WindowEventKind::key_down,0xffc3));
    assert(e && std::get<KeyEvent>(*e).key==Key::f6);
    e = x11.translate(key(WindowEventKind::key_up, 0xffe3));
    assert(e && !(std::get<KeyEvent>(*e).modifiers & static_cast<std::uint8_t>(Modifier::control)));

    WindowEvent up{}; up.kind = WindowEventKind::mouse_up; up.code = 2;
    e = x11.translate(up);
    assert(e && std::get<PointerEvent>(*e).button == MouseButton::middle);

    WindowEvent resize{}; resize.kind = WindowEventKind::resize;
    assert(!x11.translate(resize));
}
