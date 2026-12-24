# GPUI text Find

text_find_element.hpp provides TextEditorFindState, FindBarElement,
SearchableTextEditorElement and a ready SearchableTextEditorView. The shared
state retains an existing TextEditorState, a bounded query TextField, an
owned source snapshot and nonoverlapping literal byte ranges. The normal
Element composition renders the query, previous/next buttons, ASCII case
toggle, wrap toggle and status above the actual multiline editor.

FindOpen optionally seeds the query from a bounded single-line selection.
Enter and Shift+Enter in the query select next and previous matches; Escape
closes Find and explicitly returns editor focus. FindNext can also be bound
at the editor context, retaining editor focus while moving the selection.
All changes use Context notify/focus through the component listener. A host
can supply the existing editor key to SearchableTextEditorElement to retain
its prior input identity.
The native CompositionEvent route paints query preedit while preserving the
committed query/matches, then applies the actual committed text. Enter during
preedit does not navigate a previous match; Escape cancels preedit before a
later Escape closes Find.

The default search folds ASCII A through Z. Non-ASCII UTF-8 remains exact;
the case toggle selects entirely byte-exact matching. Match ranges retain
their original source-byte positions. Visual selection expands to the
supported Core grapheme boundaries, so a match inside a combining cluster
does not place the interactive caret inside that cluster. Find never edits
document bytes and works with read-only editors.

The default maximum is 4096 stored matches and 256 query bytes, with explicit
upper bounds of 65536 matches and 4096 query bytes. A capped result shows a
plus marker. Query input rejects invalid UTF-8, newlines and excess bytes
without replacing the prior query. Document edits rebuild the open result
set, and moving the editor selection clears a stale active match. Wrap can
be disabled to report a reached result boundary.

The current API provides literal Find. Replacement, regular-expression
patterns, Unicode case folding and background search are future features.
The grapheme behavior follows the supported Core implementation.

AX metadata includes the query value/action, real next/previous buttons,
checked options, status and actual editor value. Hosts pass
text_find_accessibility_action when dispatching AX value changes.

CXDBG Workbench integrates this component over explicitly supplied source
content. Ctrl+F opens loaded source and Find; Alt+Down and Alt+Up navigate
matches inside the editor. Menus and the command palette use the same
FindOpen action. Missing source continues through the existing visible
error/notification path. Recorded paths are never implicitly opened.

The gpui-text-find and cxdbg-gpui-workbench unit sources cover state, bounded
matches, byte/grapheme ranges, real View keyboard/focus, source edit refresh,
read-only documents and AX routing. No build or test execution was performed.
