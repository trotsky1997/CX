#include "file_dialog.hpp"
#include <string_view>

namespace cx::gpui {
namespace {
void append_utf16(std::vector<char16_t>& out, std::string_view text) {
    for (std::size_t offset = 0; offset < text.size();) {
        const auto first = static_cast<unsigned char>(text[offset++]);
        unsigned scalar = first;
        unsigned rest = first < 0x80 ? 0 : first >= 0xC2 && first <= 0xDF ? 1 :
            first >= 0xE0 && first <= 0xEF ? 2 : first >= 0xF0 && first <= 0xF4 ? 3 : 4;
        if (rest == 4 || rest > text.size() - offset) { out.push_back(u'\uFFFD'); continue; }
        if (rest) scalar &= (1u << (6 - rest)) - 1u;
        unsigned consumed = 0;
        while (consumed < rest && (static_cast<unsigned char>(text[offset]) & 0xC0) == 0x80) {
            scalar = (scalar << 6) | (static_cast<unsigned char>(text[offset++]) & 0x3F);
            ++consumed;
        }
        const unsigned minimum = rest == 1 ? 0x80 : rest == 2 ? 0x800 : rest == 3 ? 0x10000 : 0;
        if (consumed != rest || scalar < minimum || scalar > 0x10FFFF ||
            (scalar >= 0xD800 && scalar <= 0xDFFF) || scalar == 0) scalar = 0xFFFD;
        if (scalar <= 0xFFFF) out.push_back(static_cast<char16_t>(scalar));
        else {
            scalar -= 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 + (scalar >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00 + (scalar & 0x3FF)));
        }
    }
}
} // namespace

std::vector<char16_t> build_file_dialog_filter(const std::vector<FileDialogFilter>& filters) {
    const std::vector<FileDialogFilter> fallback{{"All files", {"*"}}};
    const auto& source = filters.empty() ? fallback : filters;
    std::vector<char16_t> result;
    for (const auto& filter : source) {
        append_utf16(result, filter.name.empty() ? "Files" : filter.name);
        result.push_back(u'\0');
        bool first = true;
        for (auto extension : filter.extensions) {
            if (extension.starts_with('.')) extension.erase(0, 1);
            if (extension.empty() || extension.find_first_of("/\\;") != std::string::npos) continue;
            if (!first) append_utf16(result, ";");
            first = false;
            append_utf16(result, extension == "*" ? "*.*" : "*." + extension);
        }
        if (first) append_utf16(result, "*.*");
        result.push_back(u'\0');
    }
    result.push_back(u'\0');
    return result;
}
} // namespace cx::gpui
