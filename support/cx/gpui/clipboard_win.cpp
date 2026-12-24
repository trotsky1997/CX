#ifdef _WIN32

#include "clipboard.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <limits>
#include <string>
#include <vector>

namespace cx::gpui {
namespace {

class ClipboardSession {
public:
    explicit ClipboardSession(HWND owner) : open_(OpenClipboard(owner) != FALSE) {}
    ~ClipboardSession() { if (open_) CloseClipboard(); }
    explicit operator bool() const noexcept { return open_; }
    ClipboardSession(const ClipboardSession&) = delete;
    ClipboardSession& operator=(const ClipboardSession&) = delete;
private:
    bool open_;
};

std::expected<std::wstring, std::string> to_wide(std::string_view input) {
    if (input.find('\0') != std::string_view::npos)
        return std::unexpected("clipboard text contains NUL");
    if (input.empty()) return std::wstring{};
    if (input.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return std::unexpected("clipboard text is too large");
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                                          static_cast<int>(input.size()), nullptr, 0);
    if (count <= 0) return std::unexpected("clipboard text is not valid UTF-8");
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                            static_cast<int>(input.size()), result.data(), count) != count)
        return std::unexpected("UTF-8 conversion failed");
    return result;
}

std::expected<std::string, std::string> to_utf8(const wchar_t* input, int count) {
    if (count == 0) return std::string{};
    const int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input, count,
                                          nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return std::unexpected("clipboard contains invalid Unicode text");
    std::string result(static_cast<std::size_t>(bytes), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input, count, result.data(),
                            bytes, nullptr, nullptr) != bytes)
        return std::unexpected("Unicode conversion failed");
    return result;
}

} // namespace

std::expected<std::string, std::string>
read_clipboard_text(NativeWindow ownWindow, std::size_t max_bytes) {
    if (!ownWindow.handle) return std::unexpected("invalid owner window");
    ClipboardSession session(reinterpret_cast<HWND>(ownWindow.handle));
    if (!session) return std::unexpected("could not open clipboard");
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT))
        return std::unexpected("clipboard has no Unicode text");
    HANDLE handle = GetClipboardData(CF_UNICODETEXT);
    if (!handle) return std::unexpected("could not read clipboard data");
    const SIZE_T size = GlobalSize(handle);
    if (size < sizeof(wchar_t)) return std::unexpected("clipboard text is empty or malformed");
    const auto* data = static_cast<const wchar_t*>(GlobalLock(handle));
    if (!data) return std::unexpected("could not lock clipboard data");
    std::expected<std::string, std::string> result = std::unexpected("unterminated clipboard text");
    const std::size_t capacity = static_cast<std::size_t>(size / sizeof(wchar_t));
    std::size_t length = 0;
    while (length < capacity && data[length] != L'\0') ++length;
    if (length < capacity) {
        auto converted = to_utf8(data, static_cast<int>(length));
        if (!converted) result = std::unexpected(converted.error());
        else if (converted->size() > max_bytes)
            result = std::unexpected("clipboard text exceeds byte limit");
        else result = std::move(*converted);
    }
    GlobalUnlock(handle);
    return result;
}

std::expected<void, std::string>
write_clipboard_text(NativeWindow ownWindow, std::string_view utf8) {
    if (!ownWindow.handle) return std::unexpected("invalid owner window");
    auto wide = to_wide(utf8);
    if (!wide) return std::unexpected(wide.error());
    if (wide->size() >= std::numeric_limits<std::size_t>::max() / sizeof(wchar_t))
        return std::unexpected("clipboard text is too large");
    const std::size_t bytes = (wide->size() + 1) * sizeof(wchar_t);
    ClipboardSession session(reinterpret_cast<HWND>(ownWindow.handle));
    if (!session) return std::unexpected("could not open clipboard");
    if (!EmptyClipboard()) return std::unexpected("could not clear clipboard");
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory) return std::unexpected("could not allocate clipboard data");
    void* locked = GlobalLock(memory);
    if (!locked) {
        GlobalFree(memory);
        return std::unexpected("could not lock clipboard data");
    }
    auto* target = static_cast<wchar_t*>(locked);
    for (std::size_t i = 0; i < wide->size(); ++i) target[i] = (*wide)[i];
    target[wide->size()] = L'\0';
    GlobalUnlock(memory);
    if (!SetClipboardData(CF_UNICODETEXT, memory)) {
        GlobalFree(memory);
        return std::unexpected("could not set clipboard data");
    }
    return {};
}

} // namespace cx::gpui

#endif // _WIN32
