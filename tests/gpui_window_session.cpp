#include "cx/gpui/window_session.hpp"

#include <cassert>
#include <limits>
#include <optional>

using namespace cx::gpui;

namespace {
WindowEvent event(WindowEventKind kind) {
    WindowEvent result{};
    result.kind = kind;
    return result;
}

void test_window_state() {
    WindowSessionEvents state(NativeKeySet::win32);
    state.reset(800, 600);
    assert(state.size().width == 800 && state.size().height == 600);
    assert(!state.focused() && !state.closed());
    assert(!state.consume(event(WindowEventKind::focus)));
    assert(state.focused());
    auto resize = event(WindowEventKind::resize);
    resize.width = 0;
    resize.height = 0;
    assert(!state.consume(resize));
    assert(state.size().width == 0 && state.size().height == 0);
    resize.width = 1024;
    resize.height = 768;
    (void)state.consume(resize);
    assert(state.size().width == 1024 && state.size().height == 768);
    auto dpi = event(WindowEventKind::dpi);
    dpi.width=1024; dpi.height=768;
    dpi.scale = 1.5f;
    (void)state.consume(dpi);
    assert(state.scale() == 1.5f);
    assert(state.size().width==1024 && state.size().height==768);
    dpi.scale = std::numeric_limits<float>::quiet_NaN();
    (void)state.consume(dpi);
    dpi.scale = -1;
    (void)state.consume(dpi);
    assert(state.scale() == 1.5f);
    (void)state.consume(event(WindowEventKind::blur));
    assert(!state.focused());
    (void)state.consume(event(WindowEventKind::close));
    assert(state.closed());
    (void)state.consume(resize);
    assert(state.closed());
    state.reset(12, 34);
    assert(!state.closed() && state.scale() == 1);
}

void test_input_conversion() {
    WindowSessionEvents state(NativeKeySet::win32);
    state.reset(100, 100);
    auto down = event(WindowEventKind::key_down);
    down.code = 0x11;
    (void)state.consume(down);
    auto text = event(WindowEventKind::text);
    text.text = "a";
    assert(!state.consume(text));
    (void)state.consume(event(WindowEventKind::blur));
    auto input = state.consume(text);
    assert(input && std::holds_alternative<TextEvent>(*input));
    assert(std::get<TextEvent>(*input).text == "a");
    auto wheel = event(WindowEventKind::wheel);
    wheel.x = 10;
    wheel.y = 20;
    wheel.delta = 0.5f;
    wheel.wheel_axis = WindowWheelAxis::horizontal;
    input = state.consume(wheel);
    assert(input && std::holds_alternative<PointerEvent>(*input));
    const auto& pointer = std::get<PointerEvent>(*input);
    assert(pointer.kind == PointerEvent::Kind::wheel);
    assert(pointer.wheel_x == 24 && pointer.wheel_y == 0);
    (void)state.consume(event(WindowEventKind::close));
    assert(!state.consume(text));
}

void test_x11_keys() {
    WindowSessionEvents state(NativeKeySet::x11);
    state.reset(10, 10);
    auto key = event(WindowEventKind::key_down);
    key.code = 0xff09;
    auto input = state.consume(key);
    assert(input && std::holds_alternative<KeyEvent>(*input));
    assert(std::get<KeyEvent>(*input).key == Key::tab);
    assert(!std::get<KeyEvent>(*input).repeat);
    input = state.consume(key);
    assert(input && std::get<KeyEvent>(*input).repeat);
    (void)state.consume(event(WindowEventKind::blur));
    input = state.consume(key);
    assert(input && !std::get<KeyEvent>(*input).repeat);
}
}

int main() {
    test_window_state();
    test_input_conversion();
    test_x11_keys();
}
