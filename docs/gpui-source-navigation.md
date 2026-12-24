# GPUI source navigation

go_to_line_element.hpp supplies TextEditorGoToLineState, GoToLineBarElement,
NavigableTextEditorElement and a ready NavigableTextEditorView. The normal
Element composition adds a line query above the existing searchable editor,
retaining its previous Find and editor IDs. Hosts can keep an explicit
legacy editor key while introducing navigation.

GoToLineOpen seeds the draft with the actual current line and selects that
draft for replacement. The query accepts a positive line or line:column,
including surrounding spaces. Enter commits a valid navigation and returns
editor focus; Escape closes without moving selection. Invalid, zero,
overflowing and out-of-range positions retain the previous editor selection
and show the error at the query. Draft input is bounded to 64 UTF-8 bytes and
uses the same single-line and composition boundaries as other text fields.
Composition Enter does not navigate an uncommitted draft.

Lines and navigation columns are one-based. Columns count the supported Core
grapheme clusters on the selected line. A tab and an emoji cluster each count
once, and the end-of-line caret is one extra valid column. An empty trailing
line after LF is navigable. This explicit editing coordinate differs from
recorded debugger byte/UTF-16/display-column data.

The state reuses TextBuffer line starts and the actual editor selection and
scroll reveal. EditorGoToLine supports an explicit column and optional
selection extension. Navigation leaves text and undo records intact and
works with read-only source. Navigating also updates the composed Find
selection state instead of retaining a stale active match.

Normal Context listeners notify and request query/editor focus. AX metadata
contains the actual query value/action, Go/Close buttons, status and composed
Find/editor data. Hosts dispatch AX value changes with
go_to_line_accessibility_action. GoToLineSubmit is also an explicit typed
action; callers do not need to manufacture key events.

CXDBG Workbench consumes this component in its real Source Dock panel.
Ctrl+G, Navigate menu and command palette all use the same loaded-source
action. Missing source reports the existing visible error and notification.
The existing source input key remains unchanged, and no source path is read
by navigation. The native Window/PlatformEventAdapter entry carries Ctrl+G
through the Windows/X11 key maps.

gpui-go-to-line unit source covers line/grapheme mapping, empty trailing
lines, invalid positions and bounded drafts, selection extension, unchanged
undo semantics, normal View keyboard/focus, Find interaction and AX actions.
CXDBG's unit source covers its actual loaded read-only application route.
examples/gpui-source-navigation supplies a headless normal View entry.
No compilation, test or native application execution was performed.
