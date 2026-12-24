# Declarative multiline editor

The reusable DocumentEditor model in editor_view.hpp renders a real
TextEditorElement plus a line/column and selection status. Main.cpp uses
the normal View, InputEvent, Dispatcher and Scene path without creating
an operating-system window.

A normal GPUI window host forwards ordinary text/key/pointer input to
View::dispatch, requests a frame through on_invalidate and draws for the
current viewport. It should call View::blur for its window blur event.
The component's focus listener also handles focus changes between
declarative elements and removal of the focused editor.

The optional text_editor_ime.hpp converts existing ImeEvent and portable
WindowEvent composition fields to an owning action. Forward the resulting
action through View::dispatch_action. Ordinary non-IME text continues
through TextEvent.

The optional text_editor_clipboard.hpp binds the existing clipboard API
for a caller-owned NativeWindow. Binding does not read the clipboard.
Only explicit copy/cut/paste operations invoke the configured provider;
this scene example deliberately configures no system clipboard.

The editor accepts LF multiline text and normalizes CRLF input. Offsets
and selection lengths are UTF-8 bytes; the status uses the existing
monospace TextLayout cells. It does not implement soft wrapping or full
grapheme/font shaping.

No example or unit test was built or run while writing these sources.
