#include "accessible_text_selection.hpp"

#include <algorithm>
#include <cstdint>

namespace cx::gpui {
namespace {

bool continuation(unsigned char byte) noexcept {
    return (byte & 0xc0U) == 0x80U;
}

} // namespace

std::optional<std::size_t> utf8_boundary_to_utf16(
    std::string_view text, std::size_t byte_offset) noexcept {
    if (byte_offset > text.size()) return std::nullopt;

    std::size_t bytes = 0;
    std::size_t units = 0;
    while (bytes < byte_offset) {
        const auto lead = static_cast<unsigned char>(text[bytes]);
        std::size_t width = 0;
        std::size_t scalar = 0;
        if (lead <= 0x7fU) { width = 1; scalar = lead; }
        else if ((lead & 0xe0U) == 0xc0U) { width = 2; scalar = lead & 0x1fU; }
        else if ((lead & 0xf0U) == 0xe0U) { width = 3; scalar = lead & 0x0fU; }
        else if ((lead & 0xf8U) == 0xf0U) { width = 4; scalar = lead & 0x07U; }
        else return std::nullopt;

        if (bytes + width > byte_offset || bytes + width > text.size())
            return std::nullopt;
        for (std::size_t i = 1; i < width; ++i) {
            const auto next = static_cast<unsigned char>(text[bytes + i]);
            if (!continuation(next)) return std::nullopt;
            scalar = (scalar << 6U) | (next & 0x3fU);
        }
        // Reject malformed encodings even though TextBuffer normally guarantees
        // valid input; this keeps the conversion safe for direct callers.
        if ((width == 2 && scalar < 0x80U) || (width == 3 && scalar < 0x800U) ||
            (width == 4 && scalar < 0x10000U) || scalar > 0x10ffffU ||
            (scalar >= 0xd800U && scalar <= 0xdfffU)) return std::nullopt;
        units += scalar > 0xffffU ? 2U : 1U;
        bytes += width;
    }
    return bytes == byte_offset ? std::optional<std::size_t>{units} : std::nullopt;
}

AccessibleTextSelection accessible_text_selection(
    const TextEditorState& editor, AccessibleTextSelectionPolicy policy) {
    AccessibleTextSelection result;
    result.role = AccessibilityRole::TextInput;
    result.enabled = editor.enabled();
    result.focused = editor.focused();
    result.read_only = editor.read_only();

    const auto& text = editor.text();
    const auto selection = editor.selection();
    const auto begin16 = utf8_boundary_to_utf16(text, selection.begin);
    const auto end16 = utf8_boundary_to_utf16(text, selection.end);
    const auto caret16 = utf8_boundary_to_utf16(text, editor.caret());

    // TextBuffer owns and validates these offsets; keep the projection empty if
    // an invariant is ever violated rather than publish misleading coordinates.
    if (!begin16 || !end16 || !caret16) {
        result.value.reset();
        return result;
    }

    result.caret_utf8 = editor.caret();
    result.caret_utf16 = *caret16;
    result.selection_utf8 = {selection.begin, selection.end};
    result.selection_utf16 = {*begin16, *end16};
    result.selected = !selection.empty();
    if (!policy.hidden) result.selected_text.assign(text, selection.begin, selection.size());

    if (!policy.hidden && (!editor.read_only() || policy.expose_read_only_value))
        result.value = text;
    return result;
}

} // namespace cx::gpui
