# Grapheme-aware GPUI editing

TextBuffer, TextField, TextEditorState and TextLayout now consume Core's
grapheme.hpp through a borrowed GraphemeText adapter. The adapter uses the
public checked TextView, byte slicing and grapheme_at APIs. It does not keep
borrowed text beyond its source owner's lifetime.

Normal Left/Right and Shift selection move by supported grapheme clusters.
Backspace/Delete remove a whole cluster, including a supported combining-mark,
emoji modifier, regional-indicator pair or ZWJ sequence. TextField and
TextEditorState interactive selection setters reject offsets inside a cluster.
Edits, undo/redo and committed IME text align the resulting caret if inserted
marks join adjacent text.

All public source positions remain UTF-8 byte offsets. TextBuffer::set_selection
continues to accept scalar byte boundaries for byte-oriented consumers and IME
replacement protocols; set_grapheme_selection is the explicit interactive API.
IME preedit caret/selection offsets remain platform-protocol byte offsets;
display layout maps those offsets to the supported cluster's leading edge.
The multiline editor still normalizes incoming CRLF to LF.

TextLayout computes widths using Core's terminal-cell estimates and keeps
clusters intact when wrapping. Horizontal hit testing, preferred-column
vertical movement, tab expansion, selection rectangles and caret reveal all
use that layout. A CRLF byte pair is one newline boundary. Malformed external
TextLayout input keeps scalar/replacement-cell fallback; editable text continues
to require valid UTF-8.

This scope is Core's documented subset, including its listed combining ranges,
variation selectors, emoji modifiers, regional-indicator pairs and ZWJ handling.
It does not claim full UAX #29, Indic/Hangul/prepend/spacing-mark coverage,
bidirectional text or proportional font shaping.

Unit source exercises real buffer and field deletion/selection, layout and
hit positions, wrap/CRLF boundaries, committed IME text, normal editor View
input, and clipboard cut/paste with owned UTF-8. The source was registered
without compilation or test execution.
