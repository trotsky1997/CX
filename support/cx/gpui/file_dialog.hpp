#pragma once

#include "window.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace cx::gpui {

struct FileDialogFilter {
    std::string name;
    // Extensions without a leading wildcard, for example {"png", "jpg"}.
    std::vector<std::string> extensions;
};

enum class FileDialogStatus { selected, cancelled, failed };

struct FileDialogResult {
    FileDialogStatus status{FileDialogStatus::failed};
    std::optional<std::filesystem::path> path;
    std::string error;
};

// Builds a Windows-style UTF-16 filter multi-string, including its final NUL.
// Each filter contributes a display name and a semicolon-separated wildcard
// pattern. An empty filter list produces an All files filter.
std::vector<char16_t> build_file_dialog_filter(
    const std::vector<FileDialogFilter>& filters);

// These calls display a native dialog only when explicitly invoked. The caller
// supplies the owning native window handle; all returned paths own their data.
FileDialogResult open_file_dialog(
    NativeWindow owner, const std::vector<FileDialogFilter>& filters = {});
FileDialogResult save_file_dialog(
    NativeWindow owner, const std::vector<FileDialogFilter>& filters = {});

} // namespace cx::gpui
