#pragma once
#include "counter_view.hpp"
#include "../../support/cx/gpui/window.hpp"
#include "../../support/cx/gpui/renderer.hpp"
#include "../../support/cx/gpui/platform_events.hpp"
#include <chrono>
#include <iostream>
#include <thread>

namespace gpui_declarative_demo {
inline int run() {
    std::string error;
    auto window=Window::open(WindowOptions{"CX declarative counter",760,360,true},error);
    if (!window) { std::cerr<<error<<'\n'; return 1; }
    auto renderer=Renderer::open(window->native(),error);
    if (!renderer) { std::cerr<<error<<'\n'; return 1; }
    View<Counter> view(Counter{});
    view.on_invalidate([&]{window->request_redraw();});
    view.bind_keys({{"ctrl-enter",Action::of(Increment{}),"Counter"},
                    {"ctrl-backspace",Action::of(Reset{}),"Counter"}});
#ifdef _WIN32
    PlatformEventAdapter adapter(NativeKeySet::win32);
#else
    PlatformEventAdapter adapter(NativeKeySet::x11);
#endif
    ImageStore images; Size size{760,360}; bool redraw=true, focused=false;
    while (!window->closed()) {
        std::vector<WindowEvent> events;
        if (!window->poll(events,error)) { std::cerr<<error<<'\n'; return 1; }
        for (const auto& event : events) {
            if (event.kind==WindowEventKind::close) { window->close(); break; }
            if (event.kind==WindowEventKind::resize) { size={float(event.width),float(event.height)}; redraw=true; }
            if (event.kind==WindowEventKind::redraw || event.kind==WindowEventKind::dpi) redraw=true;
            if (event.kind==WindowEventKind::blur) { view.cancel_pointer(); redraw=true; }
            if (auto input=adapter.translate(event)) {
                try { (void)view.dispatch(*input); } catch (const std::exception& exception) { std::cerr<<exception.what()<<'\n'; return 1; }
            }
        }
        if (window->closed()) break;
        if (size.width>0 && size.height>0 && (redraw || view.needs_frame())) {
            Scene scene;
            if (!view.draw(scene,{0,0,size.width,size.height},error)) { std::cerr<<error<<'\n'; return 1; }
            if (!focused) { focused=view.focus("increment"); }
            if (!renderer->render(scene,images,size,RenderOptions{rgb(0x171717),1},error)) { std::cerr<<error<<'\n'; return 1; }
            redraw=false;
        }
        if (events.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    return 0;
}
}
