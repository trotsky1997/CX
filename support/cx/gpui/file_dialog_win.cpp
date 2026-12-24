#include "file_dialog.hpp"

#include <algorithm>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#endif

namespace cx::gpui {
namespace {

#ifdef _WIN32
bool to_wide(const std::string& input, std::wstring& output) {
    if (input.empty()) { output.clear(); return true; }
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
        input.data(), static_cast<int>(input.size()), nullptr, 0);
    if (size <= 0) return false;
    output.resize(static_cast<size_t>(size));
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
        static_cast<int>(input.size()), output.data(), size) == size;
}

std::wstring filter_wide(const std::vector<FileDialogFilter>& filters) {
    const auto utf16 = build_file_dialog_filter(filters);
    std::wstring result;
    result.reserve(utf16.size());
    for (char16_t c : utf16) result.push_back(static_cast<wchar_t>(c));
    return result;
}

FileDialogResult show_dialog(NativeWindow owner,
                             const std::vector<FileDialogFilter>& filters,
                             bool save) {
    std::wstring wide_filter = filter_wide(filters);
    std::vector<wchar_t> filename(32768, L'\0');
    OPENFILENAMEW request{};
    request.lStructSize = sizeof(request);
    request.hwndOwner = reinterpret_cast<HWND>(owner.handle);
    request.lpstrFilter = wide_filter.data();
    request.nFilterIndex = 1;
    request.lpstrFile = filename.data();
    request.nMaxFile = static_cast<DWORD>(filename.size());
    request.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (save) {
        request.Flags |= OFN_OVERWRITEPROMPT;
        request.lpstrDefExt = nullptr;
    } else {
        request.Flags |= OFN_FILEMUSTEXIST;
    }

    const BOOL accepted = save ? GetSaveFileNameW(&request) : GetOpenFileNameW(&request);
    if (!accepted) {
        const DWORD code = CommDlgExtendedError();
        if (code == 0) return {FileDialogStatus::cancelled, std::nullopt, {}};
        return {FileDialogStatus::failed, std::nullopt,
                "Windows file dialog failed (code " + std::to_string(code) + ")"};
    }
    return {FileDialogStatus::selected,
            std::filesystem::path(std::wstring(filename.data())), {}};
}
#endif

} // namespace

FileDialogResult open_file_dialog(
    NativeWindow owner, const std::vector<FileDialogFilter>& filters) {
#ifdef _WIN32
    return show_dialog(owner, filters, false);
#else
    (void)owner; (void)filters;
    return {FileDialogStatus::failed, std::nullopt,
            "Native file dialogs are only available on Windows"};
#endif
}

FileDialogResult save_file_dialog(
    NativeWindow owner, const std::vector<FileDialogFilter>& filters) {
#ifdef _WIN32
    return show_dialog(owner, filters, true);
#else
    (void)owner; (void)filters;
    return {FileDialogStatus::failed, std::nullopt,
            "Native file dialogs are only available on Windows"};
#endif
}

} // namespace cx::gpui
