// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/gpui/clipboard.hpp"
#include "../support/cx/gpui/clipboard_x11_private.hpp"

#include <X11/Xatom.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
using Clock = std::chrono::steady_clock;
using DisplayHandle = std::unique_ptr<Display, decltype(&XCloseDisplay)>;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct WindowGuard {
    Display* display;
    ::Window window;
    ~WindowGuard() {
        if (window != None) {
            cx::gpui::detail::forget_clipboard_window(display, window);
            XDestroyWindow(display, window);
            XSync(display, False);
        }
    }
};

struct Property {
    Atom type{};
    int format{};
    unsigned long count{}, remaining{};
    unsigned char* data{};
    Property(Display* display, ::Window window, Atom property) {
        const int status = XGetWindowProperty(display, window, property, 0,
            LONG_MAX / 4, False, AnyPropertyType, &type, &format, &count,
            &remaining, &data);
        if (status != Success) {
            if (data) XFree(data);
            data = nullptr;
            throw std::runtime_error("XGetWindowProperty failed");
        }
    }
    Property(const Property&) = delete;
    Property& operator=(const Property&) = delete;
    ~Property() { if (data) XFree(data); }
};

// Dispatch only clipboard events on the owner connection. The requestor
// connection retains its unrelated events for the application's event loop.
Bool owner_event(Display*, XEvent* event, XPointer) {
    return event->type == SelectionRequest || event->type == SelectionClear ||
        (event->type == PropertyNotify && event->xproperty.state == PropertyDelete);
}

struct EventMatch {
    ::Window window;
    Atom property;
    Atom selection;
    int kind;
};

Bool requestor_event(Display*, XEvent* event, XPointer pointer) {
    const auto& match = *reinterpret_cast<EventMatch*>(pointer);
    if (match.kind == SelectionNotify)
        return event->type == SelectionNotify &&
            event->xselection.requestor == match.window &&
            event->xselection.selection == match.selection;
    return event->type == PropertyNotify &&
        event->xproperty.window == match.window &&
        event->xproperty.atom == match.property &&
        event->xproperty.state == PropertyNewValue;
}

XEvent await_event(Display* owner, Display* requestor, EventMatch match) {
    const auto deadline = Clock::now() + std::chrono::seconds(10);
    while (Clock::now() < deadline) {
        XEvent event{};
        while (XCheckIfEvent(owner, &event, owner_event, nullptr)) {
            (void)cx::gpui::detail::handle_clipboard_event(owner, event);
            XFlush(owner);
            if (Clock::now() >= deadline) throw std::runtime_error("owner dispatch timed out");
        }
        if (XCheckIfEvent(requestor, &event, requestor_event,
                          reinterpret_cast<XPointer>(&match))) return event;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    throw std::runtime_error("clipboard event timed out");
}

void request_text(Display* owner, Display* reader, ::Window requestor,
                  Atom clipboard, Atom utf8, Atom property) {
    XConvertSelection(reader, clipboard, utf8, property, requestor, CurrentTime);
    XFlush(reader);
    const auto event = await_event(owner, reader,
        {requestor, property, clipboard, SelectionNotify});
    require(event.xselection.property == property, "selection conversion refused");
}

void delete_property(Display* reader, ::Window requestor, Atom property) {
    XDeleteProperty(reader, requestor, property);
    XFlush(reader);
}

void run_test(Display* owner, Display* reader) {
    WindowGuard source{owner, XCreateSimpleWindow(owner, DefaultRootWindow(owner),
                                                  0, 0, 1, 1, 0, 0, 0)};
    WindowGuard target{reader, XCreateSimpleWindow(reader, DefaultRootWindow(reader),
                                                   0, 0, 1, 1, 0, 0, 0)};
    require(source.window != None && target.window != None, "could not create fixture windows");
    XSelectInput(reader, target.window, PropertyChangeMask);
    XSync(reader, False);
    XSelectInput(owner, target.window, FocusChangeMask);
    XSync(owner, False);
    const Atom clipboard = XInternAtom(reader, "CLIPBOARD", False);
    const Atom utf8 = XInternAtom(reader, "UTF8_STRING", False);
    const Atom incr = XInternAtom(reader, "INCR", False);
    const Atom property = XInternAtom(reader, "_CX_TEST_SEND", False);
    const Atom unrelated = XInternAtom(reader, "_CX_TEST_SEND_UNRELATED", False);

    const long units = XMaxRequestSize(owner);
    require(units > 0 && static_cast<unsigned long>(units) <
        static_cast<unsigned long>((INT_MAX - 16) / 4), "unsupported X11 request size");
    const std::size_t request_bytes = static_cast<std::size_t>(units) * 4;
    std::string large;
    const std::string fragment = "clipboard \xf0\x9f\x99\x82 \xe6\x96\x87\n";
    while (large.size() <= request_bytes) large += fragment;

    cx::gpui::NativeWindow native{};
    native.display = owner;
    native.handle = source.window;
    const auto written = cx::gpui::write_clipboard_text(native, large);
    if (!written) throw std::runtime_error("large clipboard write failed: " + written.error());
    require(XGetSelectionOwner(reader, clipboard) == source.window, "clipboard owner mismatch");

    const unsigned char marker = 'u';
    XChangeProperty(reader, target.window, unrelated, XA_STRING, 8, PropModeReplace, &marker, 1);
    XFlush(reader);
    request_text(owner, reader, target.window, clipboard, utf8, property);
    {
        Property announcement(reader, target.window, property);
        require(announcement.type == incr && announcement.format == 32 &&
            announcement.count == 1 && announcement.remaining == 0 && announcement.data,
            "invalid INCR announcement");
        const auto length = *reinterpret_cast<const unsigned long*>(announcement.data);
        require(length == large.size(), "incorrect INCR length");
    }
    const std::string small = "direct UTF-8 \xf0\x9f\x99\x82";
    require(cx::gpui::write_clipboard_text(native, small).has_value(), "clipboard update failed");

    // The announcement's PropertyNewValue may still be queued after SelectionNotify.
    // Consume it before deleting the announcement and waiting for the first chunk.
    EventMatch chunk_match{target.window, property, clipboard, PropertyNotify};
    XEvent pending{};
    while (XCheckIfEvent(reader, &pending, requestor_event,
                         reinterpret_cast<XPointer>(&chunk_match))) {}
    delete_property(reader, target.window, property);
    std::string received;
    const auto deadline = Clock::now() + std::chrono::seconds(30);
    for (;;) {
        require(Clock::now() < deadline, "INCR transfer timed out");
        (void)await_event(owner, reader, chunk_match);
        Property chunk(reader, target.window, property);
        require(chunk.type == utf8 && chunk.format == 8 && chunk.remaining == 0,
                "invalid INCR chunk type or format");
        if (chunk.count == 0) {
            delete_property(reader, target.window, property);
            break;
        }
        require(chunk.data && received.size() <= large.size() &&
            chunk.count <= large.size() - received.size(), "oversized INCR chunk");
        received.append(reinterpret_cast<const char*>(chunk.data), chunk.count);
        delete_property(reader, target.window, property);
    }
    require(received == large, "INCR payload mismatch");

    EventMatch unrelated_match{target.window, unrelated, clipboard, PropertyNotify};
    require(XCheckIfEvent(reader, &pending, requestor_event,
                        reinterpret_cast<XPointer>(&unrelated_match)),
            "unrelated property event was consumed");
    {
        Property value(reader, target.window, unrelated);
        require(value.type == XA_STRING && value.format == 8 && value.count == 1 &&
            value.data && value.data[0] == marker, "unrelated property changed");
    }

    XWindowAttributes attributes{};
    require(XGetWindowAttributes(owner, target.window, &attributes) &&
            attributes.your_event_mask == FocusChangeMask, "requestor mask was not restored");
    request_text(owner, reader, target.window, clipboard, utf8, property);
    {
        Property direct(reader, target.window, property);
        require(direct.type == utf8 && direct.format == 8 && direct.remaining == 0 &&
            direct.count == small.size() && direct.data &&
            std::memcmp(direct.data, small.data(), small.size()) == 0,
            "direct transfer mismatch");
    }
    delete_property(reader, target.window, property);

    WindowGuard abandoned{reader, XCreateSimpleWindow(reader, DefaultRootWindow(reader),
                                                      0, 0, 1, 1, 0, 0, 0)};
    XSync(reader, False);
    require(cx::gpui::write_clipboard_text(native, large).has_value(), "second large copy failed");
    request_text(owner, reader, abandoned.window, clipboard, utf8, property);
    XDeleteProperty(reader, abandoned.window, property);
    XDestroyWindow(reader, abandoned.window);
    XSync(reader, False);
    abandoned.window = None;
    XSync(owner, False);
    while (XPending(owner)) {
        XNextEvent(owner, &pending);
        (void)cx::gpui::detail::handle_clipboard_event(owner, pending);
    }
    require(cx::gpui::write_clipboard_text(native, small).has_value(), "copy after requestor close failed");
    request_text(owner, reader, target.window, clipboard, utf8, property);
    require(Property(reader, target.window, property).count == small.size(),
            "clipboard request after abandonment failed");
}
} // namespace

int main() {
    // The caller must provide a dedicated private X11 display. Never claim
    // CLIPBOARD unless the caller explicitly opts in.
    const char* private_display = std::getenv("CX_TEST_PRIVATE_X11");
    if (!private_display || std::strcmp(private_display, "1") != 0) return 77;
    DisplayHandle owner(XOpenDisplay(nullptr), &XCloseDisplay);
    DisplayHandle reader(XOpenDisplay(nullptr), &XCloseDisplay);
    if (!owner || !reader) return 77;
    try {
        run_test(owner.get(), reader.get());
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "X11 clipboard send test: %s\n", error.what());
        return 1;
    }
}
