#pragma once

#include "window.hpp"
#include "text_clipboard.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

namespace cx::gpui {

// Call only in response to an explicit application paste action.
std::expected<std::string, std::string>
read_clipboard_text(NativeWindow ownWindow, std::size_t max_bytes);

// Call only in response to an explicit application copy action.
std::expected<void, std::string>
write_clipboard_text(NativeWindow ownWindow, std::string_view utf8);

[[nodiscard]] inline TextClipboard native_text_clipboard(NativeWindow own_window) {
    return {
        [own_window](std::size_t limit) { return read_clipboard_text(own_window,limit); },
        [own_window](std::string_view text) { return write_clipboard_text(own_window,text); }
    };
}

} // namespace cx::gpui
