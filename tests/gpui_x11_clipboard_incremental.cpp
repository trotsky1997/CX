// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/gpui/clipboard_x11_incremental.hpp"

#include <X11/Xatom.h>

#include <array>
#include <cassert>
#include <chrono>
#include <memory>
#include <string_view>
#include <thread>

namespace {
using Clock = std::chrono::steady_clock;
using DisplayHandle = std::unique_ptr<Display, decltype(&XCloseDisplay)>;

bool wait_for_delete(Display* display, ::Window window, Atom property, Clock::time_point deadline) {
    struct EventKey { ::Window window; Atom property; } key{window, property};
    const auto matches = [](Display*, XEvent* event, XPointer context) -> Bool {
        const auto& wanted = *reinterpret_cast<EventKey*>(context);
        return event->type == PropertyNotify && event->xproperty.window == wanted.window &&
            event->xproperty.atom == wanted.property && event->xproperty.state == PropertyDelete;
    };
    XEvent event{};
    while (Clock::now() < deadline) {
        if (XCheckIfEvent(display, &event, matches, reinterpret_cast<XPointer>(&key))) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

void run_stream(Display* reader, Display* writer, std::size_t limit, bool too_large) {
    const auto requestor = XCreateSimpleWindow(reader, DefaultRootWindow(reader), 0, 0, 1, 1, 0, 0, 0);
    const auto property = XInternAtom(reader, "_CX_TEST_INCR_BYTES", False);
    const auto unrelated = XInternAtom(reader, "_CX_TEST_INCR_UNRELATED", False);
    const auto incremental = XInternAtom(reader, "INCR", False);
    const auto utf8 = XInternAtom(reader, "UTF8_STRING", False);
    XSelectInput(reader, requestor, PropertyChangeMask);
    XSync(reader, False);
    XSelectInput(writer, requestor, PropertyChangeMask);
    const unsigned long announced = 1;
    XChangeProperty(writer, requestor, property, incremental, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char*>(&announced), 1);
    const unsigned char unrelated_value = 'u';
    XChangeProperty(writer, requestor, unrelated, XA_STRING, 8, PropModeReplace, &unrelated_value, 1);
    XSync(writer, False);

    const auto deadline = Clock::now() + std::chrono::seconds(3);
    const std::array<std::string_view, 3> parts{"start \xf0\x9f", "\x99\x82 end", ""};
    bool published = false;
    std::jthread sender([&] {
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (!wait_for_delete(writer, requestor, property, deadline)) return;
            const auto part = parts[i];
            XChangeProperty(writer, requestor, property, utf8, 8, PropModeReplace,
                            reinterpret_cast<const unsigned char*>(part.data()), static_cast<int>(part.size()));
            XFlush(writer);
            if (too_large) break;
        }
        published = true;
    });
    auto result = cx::gpui::detail::receive_incremental_clipboard_text(
        reader, requestor, property, utf8, limit, deadline);
    sender.join();
    assert(published);
    if (too_large) assert(!result);
    else assert(result && *result == "start \xf0\x9f\x99\x82 end");

    XEvent event{};
    const auto matches_unrelated = [](Display*, XEvent* candidate, XPointer context) -> Bool {
        return candidate->type == PropertyNotify &&
            candidate->xproperty.atom == *reinterpret_cast<Atom*>(context);
    };
    auto expected = unrelated;
    assert(XCheckIfEvent(reader, &event, matches_unrelated, reinterpret_cast<XPointer>(&expected)));
    XDestroyWindow(reader, requestor);
}
}

int main() {
    if (!XInitThreads()) return 77;
    DisplayHandle reader(XOpenDisplay(nullptr), &XCloseDisplay);
    DisplayHandle writer(XOpenDisplay(nullptr), &XCloseDisplay);
    if (!reader || !writer) return 77;
    run_stream(reader.get(), writer.get(), 64, false);
    run_stream(reader.get(), writer.get(), 4, true);
}
