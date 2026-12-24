# GPUI native keyboard and scroll input

Window and PlatformEventAdapter now carry explicit vertical or horizontal
wheel axes. WindowEvent.delta is a signed number of steps, positive down or
right. PointerEvent.wheel_x and wheel_y use logical pixels. The adapter's
optional second constructor argument supplies pixels per step, default 48.
Fractional steps are preserved; invalid/zero input is not dispatched.

The Windows Window procedure consumes WM_MOUSEWHEEL and WM_MOUSEHWHEEL,
converts screen coordinates into logical client pixels and normalizes the
Windows 120-unit delta. Positive vertical native delta scrolls up, while
positive horizontal native delta scrolls right.

The X11 Window path converts button 4/5 presses to vertical up/down and
button 6/7 presses to horizontal left/right. Their paired releases produce
no mouse event. Buttons 1/2/3 keep their ordinary pointer meaning.
window_wheel.hpp contains the same portable event constructors used by
the native Window procedures and the input unit sources.

Normal TextEditor and virtual DataTable input consumes those logical-pixel
deltas directly. Wheel routing follows the actual pointer hit path, retains
keyboard focus and clamps through the existing scroll models. Tables
currently consume the vertical axis; editors support both axes. No synthetic
click, caret movement or selection change is introduced by wheel conversion.
This stage does not add XInput2 smooth scrolling, gestures, inertia, platform
scroll preferences or a global input hook.

Key::f and both platform key maps support the normal Ctrl+F Find binding.
Native Ctrl/Super command text is suppressed by the adapter so shortcuts do
not also insert text. Ctrl+Alt text remains available for AltGr.
PlatformEventAdapter also translates native ime_start/ime_update/ime_cancel
and committed text into owning CompositionEvent input. The same focused
ElementTree route reaches TextField and TextEditor, using their existing
ImeController. Preedit paints without altering committed text; a successful
commit updates the retained model once and preserves its normal undo unit.
Single-line controls retain their UTF-8, newline and byte-budget boundaries.
An active native commit carries continuation state, so a different field
whose composition was cancelled by focus/editing does not accept that old
commit as a new edit.

Find, command palette, searchable ComboBox, Settings and NumberField use this
normal input path and explicit repaint notifications. Composition Enter
does not activate a selected command, change Find matches or step a number.
The existing text_editor_ime_action remains an explicit typed-action option
for hosts; hosts choose either that path or translated CompositionEvent
for each native event to avoid submitting a commit twice.

X11 now honors XFilterEvent, looks up UTF-8 text only on KeyPress, emits
ordinary/callback-style commit text, and has a real XLookupString Latin-1
fallback when no input context is available. KeyRelease retains its own
native key route. Bounded X11PreeditBuffer maps XIM character replacement
and caret positions through Core Unicode to byte positions. XIM's native
multibyte preedit conversion uses the host's existing C character locale;
this library does not change the process locale. Callback end is deferred
until the lookup can supply its corresponding commit.

gpui-native-scroll unit source uses the actual native event constructors,
PlatformEventAdapter and normal View/Scene TextEditor/DataTable consumers.
gpui-platform-events also covers key modifier/text and axis conversion.
gpui-native-composition contains normal View tests for preedit/commit,
single/multiline edits, undo, query filtering, command suppression, cancelled
focus targets and the bounded Core-backed XIM buffer. CXDBG's real loaded
source Find unit also consumes translated native committed query input.
No build, native application or test execution was performed in this session.

The same native Window path now dispatches X11 clipboard ownership/selection
requests before ordinary input translation. Native clipboard providers and
explicit text-field/material actions are described in
gpui-application-clipboard.md.
