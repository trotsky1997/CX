#pragma once

#include "clipboard.hpp"
#include "text_editor.hpp"

namespace cx::gpui {

// Optional native clipboard binding. It performs no read/write while binding;
// the State calls a provider only for an explicit copy/cut/paste operation.
[[nodiscard]] inline TextEditorClipboard text_editor_clipboard(NativeWindow own_window) {
    return native_text_clipboard(own_window);
}

} // namespace cx::gpui
