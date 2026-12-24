# GPUI X11 input method support

The Linux window adapter opens an X input method per window and first requests `XIMPreeditCallbacks | XIMStatusNothing`. The callback set reports composition start, draw updates, caret movement, and completion through the regular `Window::poll` event vector. Event strings own their UTF-8 data after polling returns; `text_cursor` is a UTF-8 byte offset.

If the input method cannot create callback style, the adapter requests `XIMPreeditNothing | XIMStatusNothing`. That mode has no visible preedit callbacks, so committed input continues through `Xutf8LookupString` as a committed text event.

The adapter does not change process locale. The embedding application is responsible for its locale and XIM environment before opening a window. Focus loss and window closure cancel active preedit state, and destruction releases the XIC, XIM, X11 window, and display resources. No synthetic input is generated.

`tests/gpui_x11_ime.cpp` is a source-only display contract fixture. It returns 77 when no X display is available; it does not synthesize keyboard or input-method events.