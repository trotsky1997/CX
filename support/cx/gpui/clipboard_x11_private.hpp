#pragma once

#include <X11/Xlib.h>

namespace cx::gpui::detail {

// Call from the UI thread's existing X11 event dispatch before ordinary translation.
bool handle_clipboard_event(Display* display, XEvent& event) noexcept;

// Release requestor subscriptions for abandoned clipboard transfers.
void expire_clipboard_transfers(Display* display) noexcept;

// Drop owner state when a native window is destroyed or closed.
void forget_clipboard_window(Display* display, ::Window window) noexcept;

} // namespace cx::gpui::detail
