#include "ime_win.hpp"

#include <cstdint>

#ifdef _WIN32
#include <imm.h>
#include <limits>
#include <utility>

#ifdef _MSC_VER
#pragma comment(lib, "Imm32.lib")
#endif
#endif

namespace cx::gpui {
namespace {

bool high_surrogate(char16_t c) { return c >= 0xd800 && c <= 0xdbff; }
bool low_surrogate(char16_t c) { return c >= 0xdc00 && c <= 0xdfff; }

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7f) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7ff) {
        out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else if (cp <= 0xffff) {
        out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else {
        out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    }
}

#ifdef _WIN32
class InputContext {
public:
    explicit InputContext(HWND hwnd) : hwnd_(hwnd), context_(ImmGetContext(hwnd)) {}
    ~InputContext() { if (context_) ImmReleaseContext(hwnd_, context_); }
    InputContext(const InputContext&) = delete;
    InputContext& operator=(const InputContext&) = delete;
    HIMC get() const noexcept { return context_; }

private:
    HWND hwnd_;
    HIMC context_;
};

bool read_text(HIMC context, DWORD index, std::u16string& text) {
    const LONG bytes = ImmGetCompositionStringW(context, index, nullptr, 0);
    if (bytes < 0 || bytes % sizeof(wchar_t) != 0) return false;
    if (bytes == 0) { text.clear(); return true; }
    std::vector<wchar_t> buffer(static_cast<std::size_t>(bytes) / sizeof(wchar_t));
    const LONG copied = ImmGetCompositionStringW(context, index, buffer.data(),
                                                  static_cast<DWORD>(bytes));
    if (copied < 0 || copied > bytes || copied % sizeof(wchar_t) != 0) return false;
    text.clear();
    for (std::size_t i = 0; i < static_cast<std::size_t>(copied) / sizeof(wchar_t); ++i)
        text.push_back(static_cast<char16_t>(buffer[i]));
    return true;
}
#endif

} // namespace

ImeText ime_utf16_to_utf8(std::u16string_view text, std::size_t cursor) {
    ImeText out;
    if (cursor > text.size()) cursor = text.size();
    for (std::size_t i = 0; i < text.size();) {
        if (i < cursor) out.cursor = out.text.size();
        std::uint32_t cp = text[i++];
        if (high_surrogate(static_cast<char16_t>(cp))) {
            if (i < text.size() && low_surrogate(text[i])) {
                cp = 0x10000 + ((cp - 0xd800) << 10) + (text[i++] - 0xdc00);
            } else cp = 0xfffd;
        } else if (low_surrogate(static_cast<char16_t>(cp))) cp = 0xfffd;
        append_utf8(out.text, cp);
        if (i <= cursor) out.cursor = out.text.size();
    }
    return out;
}

#ifdef _WIN32
std::vector<ImeEvent> WinIme::handle(HWND hwnd, UINT message, WPARAM, LPARAM lparam) {
    std::vector<ImeEvent> events;
    if (!hwnd) return events;
    if (message == WM_IME_STARTCOMPOSITION) {
        active_ = true;
        events.push_back({ImeKind::start, {}});
    } else if (message == WM_IME_ENDCOMPOSITION) {
        if (active_) events.push_back({ImeKind::cancel, {}});
        active_ = false;
    } else if (message == WM_IME_COMPOSITION) {
        if (lparam == 0) {
            if (active_) events.push_back({ImeKind::cancel, {}});
            active_ = false;
            return events;
        }
        InputContext context(hwnd);
        if (!context.get()) return events;
        if (lparam & GCS_RESULTSTR) {
            std::u16string text;
            if (read_text(context.get(), GCS_RESULTSTR, text)) {
                events.push_back({ImeKind::commit, ime_utf16_to_utf8(text, text.size())});
                active_ = false;
            }
        }
        if (lparam & (GCS_COMPSTR | GCS_CURSORPOS)) {
            std::u16string text;
            if (read_text(context.get(), GCS_COMPSTR, text)) {
                const LONG pos = ImmGetCompositionStringW(context.get(), GCS_CURSORPOS, nullptr, 0);
                const auto cursor = pos < 0 ? text.size() : static_cast<std::size_t>(pos);
                events.push_back({ImeKind::update, ime_utf16_to_utf8(text, cursor)});
                active_ = true;
            }
        }
    }
    return events;
}
#endif

} // namespace cx::gpui
