#pragma once

#include "accessibility.hpp"
#include "text_editor.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace cx::gpui {

// Ranges use half-open offsets. UTF-8 offsets are bytes; UTF-16 offsets are
// code units. The caret remains a separate offset so collapsed selections are
// represented without special cases.
struct AccessibleTextRange {
    std::size_t start{};
    std::size_t end{};
};

struct AccessibleTextSelection {
    AccessibilityRole role{AccessibilityRole::TextInput};
    bool enabled{true};
    bool focused{};
    bool read_only{};
    bool selected{};
    std::size_t caret_utf8{};
    std::size_t caret_utf16{};
    AccessibleTextRange selection_utf8{};
    AccessibleTextRange selection_utf16{};
    std::string selected_text;

    // An absent value means policy intentionally withholds the text value.
    // An empty present value means the editor is exposed and contains no text.
    std::optional<std::string> value;
};

struct AccessibleTextSelectionPolicy {
    bool hidden{};
    bool expose_read_only_value{};
};

// Projects the owning editor's actual buffer boundaries into byte and UTF-16
// coordinates. Editor text is already validated UTF-8 by TextBuffer.
[[nodiscard]] AccessibleTextSelection accessible_text_selection(
    const TextEditorState& editor,
    AccessibleTextSelectionPolicy policy = {});

// Converts a UTF-8 byte boundary to its corresponding UTF-16 code-unit offset.
// Returns nullopt for an out-of-range offset or one inside a UTF-8 sequence.
[[nodiscard]] std::optional<std::size_t> utf8_boundary_to_utf16(
    std::string_view text, std::size_t byte_offset) noexcept;

} // namespace cx::gpui
