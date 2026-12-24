#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace cx::gpui {

struct ImeText {
    std::string text;
    std::size_t cursor{}; // UTF-8 byte offset at a code point boundary.
};

// Cursor is a UTF-16 code-unit index. Clamp to the input and round down
// if it falls inside a surrogate pair. Replace unpaired surrogates with U+FFFD.
ImeText ime_utf16_to_utf8(std::u16string_view text, std::size_t cursor);

enum class ImeKind { start, update, commit, cancel };

struct ImeEvent {
    ImeKind kind;
    ImeText value;
};

#ifdef _WIN32
// Use one instance per caller-owned Unicode window on its UI thread.
// Events own their text. The caller remains responsible for message dispatch.
class WinIme {
public:
    std::vector<ImeEvent> handle(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
    void reset() noexcept { active_ = false; }

private:
    bool active_{};
};
#endif

} // namespace cx::gpui
