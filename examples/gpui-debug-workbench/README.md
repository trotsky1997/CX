# CXDBG materials workbench

The optional native cxdbg-gpui-workbench executable loads the user's explicit
program/symbol files using the existing confined load_debug_materials path.
It presents actual unit/source groups, recorded line rows, selected properties
and parser issues inside a declarative GPUI Dock workbench.

    cxdbg-gpui-workbench <workspace-root> <program-relative-path> [symbols-relative-path] [-- program-args...]

The selected program also configures a real owned local CXDBG Engine session.
Opening the view does not start it: Start/F5 explicitly launches that child,
F5 continues when stopped, F6 pauses and Shift+F5 requests termination.
Session/output Dock panels consume the actual native state, events and
stdout/stderr delivery. Closing the view requests owned-child termination.
Native backend errors and pending requests remain visible.

Source-tree selection filters the actual line table; Ctrl+Backspace clears the
filter. Source contents can be supplied by an embedding host through
WorkbenchState::provide_source(recorded_identity, owned_text, error).
Ctrl+Enter or Show loaded source opens that read-only editor and selects the
recorded line. The standalone entry does not infer source-file mappings from
paths embedded in debug information.
Ctrl+F opens literal Find over that supplied content, with Enter/Shift+Enter
for next/previous matches, Escape back to source and Alt+Down/Alt+Up within
the editor. Source bytes remain read-only.
Ctrl+G or Navigate/Go to loaded source line opens bounded line[:column]
navigation over the same supplied source. Enter moves the caret and returns
focus; invalid positions retain selection with a visible query error.
The native entry binds the Window clipboard only for explicit actions.
Ctrl+C copies a selected source fragment, or the selected material JSON while
the recorded-line table has focus. Ctrl+Shift+C in that table copies its
recorded source location. Query controls support explicit copy/cut/paste.

View/Navigate menus invoke these actual Dock/material commands. Alt+Space
opens the View menu. Ctrl+Space or Commands opens the existing command palette
with panel, material and recorded-source commands; successful commands focus
the resulting real panel or source editor. Outside clicks and focus leaving
close menus/palette without consuming the destination control's input.

The view can be embedded without a native window through View<Workbench>.
Its AX metadata composes the real child components. Unit source exercises
owned materials, filtering and original row IDs, source preview, real View
input/actions, movable persistent panels and complete AX snapshots.

The application uses the existing optional Windows/X11 renderer and CXDBG
Engine. Attach, arbitrary process memory and source-step controls are not
provided by this stage. No compilation, native application, target process or
test execution was performed while implementing these sources.
