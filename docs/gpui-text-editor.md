# Multiline TextEditor

TextEditorState owns the existing TextBuffer for committed UTF-8 text,
selection and undo/redo. It reuses TextLayout for logical rows and fallback
cell columns, ScrollViewport for the visible area, WidgetStyle for its
common appearance, and ImeController for owned preedit and target revision
tracking. No second text storage or native platform backend is introduced.

## Normal declarative use

    auto state = std::make_shared<cx::gpui::TextEditorState>(41);
    state->set_text("First line\nSecond line");
    cx::gpui::View<cx::gpui::TextEditorView> view(
        cx::gpui::TextEditorView("document", state));
    // Draw once, then focus text_editor_input_id("document").

TextEditorElement is a styled RenderOnce component for an application's
existing render function. Its on_changed and on_error listeners accept
normal Context::listener callbacks. TextEditorView is a ready Render
model that notifies after text, selection, scrolling, composition, focus
or layout changes. The free text_editor_element function supports raw
Element composition.

State and callbacks remain owned for the lifetime of the built tree.
Programmatic state changes follow the ordinary explicit-notify contract:
use View::update or Context::post through the existing Dispatcher and
notify after a change that affects the frame.

## Editing, navigation and coordinates

Ordinary TextEvent input replaces the current selection. Enter inserts LF;
Backspace/Delete can remove a line break and join adjacent lines. Tab can
insert a tab; Shift+Tab remains on the normal focus traversal path.
Ctrl/Super+A selects all, Ctrl/Super+Z undoes, and the shifted shortcut
redoes using the existing bounded TextBuffer history.

Left/Right move over Core's supported grapheme boundaries and collapse a
non-extended selection. Home/End move to the current logical line's
boundaries; Ctrl/Super+Home/End move to document boundaries. Up/Down retain
the desired visual cell column across shorter lines. Shift extends the
original anchor. Pointer down and captured pointer movement select by
the existing fallback cell layout; dragging outside the viewport can scroll.

The state exposes byte anchor/caret, sorted selection, line_count,
caret_position with byte columns, and visual_position with TextLayout
cell columns. Positions are zero-based in the API. Selection offsets inside a
supported grapheme cluster are rejected. Byte-oriented TextBuffer consumers
retain the scalar-boundary set_selection API; interactive adapters use
set_grapheme_selection. See gpui-grapheme-editing.md for the supported subset.

Committed line endings are LF. Set_text and normal insertion/paste accept
CRLF normalization using TextBuffer. Lone CR and malformed UTF-8 fail
without changing committed storage. Raw input and committed storage use
the configured maximum byte budget. Concatenated text is not passed to
the native clipboard or any host function automatically.

## Scene and scrolling

The input is an ordinary custom Element in the same ElementTree. Its
Scene paint draws the visible logical lines, selection spans, caret and
preedit underline under the current clip. Tab display expands to fixed
cells. The internal ScrollViewport provides vertical and horizontal
logical-pixel offsets; edits and caret movement reveal the caret, while
wheel scrolling can move independently of it.

This is the existing fixed-cell fallback layout, with no soft wrapping,
complete Unicode grapheme segmentation, proportional shaping, syntax coloring, line
number gutter or draggable scrollbars claimed in this stage.

## Focus, composition and clipboard

Element::on_focus now observes actual declarative focus changes.
ElementTree notifies on explicit focus, pointer focus, Tab traversal and
focus becoming unavailable. View::blur exposes host window blur; a
successful tree replacement that removes the old focus and View
destruction also release it. TextEditor uses these notifications to
hide its caret and cancel target-local preedit when focus is lost.

Preedit stays in ImeController until commit and is rendered as an
overlay. Existing ImeEvent values and WindowEvent ime_start/ime_update/
ime_cancel plus committed text can be converted by the optional
text_editor_ime.hpp and dispatched as TextEditorComposition actions.
Invalid UTF-8, boundaries, stale/inactive targets and oversized preedit
are reported. Native IME activation and candidate-window placement remain
the host platform adapter's responsibility.

The clipboard provider is empty by default. A host may configure explicit
read/write callbacks, or use text_editor_clipboard.hpp with its own
NativeWindow and the current clipboard implementation. Copy writes only
the selected owned text; cut deletes only after a successful write; paste
checks its input budget and normalizes line endings. Provider errors and
read-only edits leave text intact. No system clipboard operation occurs
merely by constructing, drawing or focusing an editor.

## Accessibility

The wrapper exposes a nested TextInput with the current owned committed
value, separate from any preedit. Selection/focus, data and layout changes
require the normal refreshed accessibility snapshot. Its value action
uses the same typed TextEditorReplace route; replacement is one normal
buffer edit and is rejected when read-only or invalid.

Use TextEditorElement::accessibility or TextEditorView::accessibility
with two available application-assigned IDs. Retain the root corresponding
to the layout and use build_element_accessibility. Pass
text_editor_accessibility_action to dispatch_element_accessibility_action
for native value changes. Larger application trees supply metadata for
their other elements through their existing combined lookup.

## Source entries

The component is header-only in text_editor.hpp and
text_editor_element.hpp, with optional clipboard/IME adapter headers.
The shared focus hook uses element.hpp, element_tree.hpp and
view_context.hpp. Tests/gpui_text_editor.cpp writes actual model and
View/Scene/input paths, line/UTF-8 navigation, selection, clipboard
providers, IME, lost focus/removal/destruction, scrolling and accessible
value actions. The reusable example is examples/gpui-text-editor.

No build, unit test, example, application, clipboard or IME operation
was executed during implementation.
