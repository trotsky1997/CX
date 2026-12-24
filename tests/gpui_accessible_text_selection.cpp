#include "cx/gpui/accessible_text_selection.hpp"

#include <cassert>
#include <memory>

namespace cx::gpui::tests {

void gpui_accessible_text_selection_unicode_ranges() {
    TextEditorState editor(1);
    assert(editor.set_text("Aé😀Z") == TextEditorResult::changed);
    assert(editor.set_selection(1, 7) == TextEditorResult::handled);

    const auto projected = accessible_text_selection(editor);
    assert(projected.role == AccessibilityRole::TextInput);
    assert(projected.selection_utf8.start == 1);
    assert(projected.selection_utf8.end == 7);
    assert(projected.selection_utf16.start == 1);
    assert(projected.selection_utf16.end == 4);
    assert(projected.caret_utf8 == 7);
    assert(projected.caret_utf16 == 4);
    assert(projected.selected);
    assert(projected.selected_text == "é😀");
    assert(projected.value && *projected.value == "Aé😀Z");
}

void gpui_accessible_text_selection_multiline_and_caret() {
    TextEditorState editor(2);
    assert(editor.set_text("x\n😀") == TextEditorResult::changed);
    assert(editor.set_selection(6, 6) == TextEditorResult::handled);

    const auto projected = accessible_text_selection(editor);
    assert(!projected.selected);
    assert(projected.selection_utf8.start == 6);
    assert(projected.selection_utf16.start == 4);
    assert(projected.caret_utf16 == 4);
    assert(projected.selected_text.empty());
}

void gpui_accessible_text_selection_value_policy() {
    TextEditorState editor(3);
    assert(editor.set_text("private") == TextEditorResult::changed);

    auto projected = accessible_text_selection(editor, {.hidden = true});
    assert(!projected.value);

    editor.set_read_only(true);
    projected = accessible_text_selection(editor);
    assert(projected.read_only);
    assert(!projected.value);
    projected = accessible_text_selection(editor, {.expose_read_only_value = true});
    assert(projected.value && *projected.value == "private");
}

void gpui_accessible_text_selection_boundary_conversion() {
    const std::string text = "a😀b";
    assert(utf8_boundary_to_utf16(text, 0) == 0);
    assert(utf8_boundary_to_utf16(text, 1) == 1);
    assert(!utf8_boundary_to_utf16(text, 2));
    assert(utf8_boundary_to_utf16(text, 5) == 3);
    assert(utf8_boundary_to_utf16(text, 6) == 4);
    assert(!utf8_boundary_to_utf16(text, 7));
}

} // namespace cx::gpui::tests

int main() {
    using namespace cx::gpui::tests;
    gpui_accessible_text_selection_unicode_ranges();
    gpui_accessible_text_selection_multiline_and_caret();
    gpui_accessible_text_selection_value_policy();
    gpui_accessible_text_selection_boundary_conversion();
}
