# Declarative command palette

`cx/gpui/command_palette_element.hpp` adds a composed `CommandPaletteElement`
using the existing bounded `CommandPalette` filter, real `TextField`, `Element`,
`ElementTree`, `View`, focus routing and `Action` types. The original value-model
API remains available. Keep the new binding in the view model to retain query,
caret, selection and command state across element rebuilds.

Each supplied `PaletteCommand` contains a unique ID, title and actual application
`Action`, including any typed payload. Optional shortcut/context strings
participate in the existing filter; shortcut labels do not register key bindings
by themselves. Disabled commands are drawn but skipped by keyboard selection and
cannot execute.

```cpp
struct Increment { static constexpr std::string_view action_name = "demo.add"; int amount; };

cx::gpui::CommandPaletteElement palette{1, {
    {"one", "Add one", cx::gpui::Action::of(Increment{1})},
    {"ten", "Add ten", cx::gpui::Action::of(Increment{10})}
}};
```

Use `palette.open(context, "commands", "return-focus-id")` to request focus on
the actual query element and notify the View. Compose
`palette.render(context, "commands")` in the same render tree; while closed it
returns a hidden element. Escape closes and requests the supplied return focus.
Commands are consumed in that palette's focused element subtree; the component
does not install a global modal input hook.

Text input, caret editing, selection and Backspace/Delete reuse the real UTF-8
TextField. Its query byte bound is explicit. Up/Down navigate enabled results;
Enter accepts the selected command; mouse rows accept the clicked command.
Result rows are real elements and Scene text/rectangles, and the bounded result
window follows keyboard selection. Query or command-list revision changes
invalidate stale row gestures. The existing filter ranks title/ID/shortcut/context
prefix and subsequence matches with ASCII case folding; this component does not
claim Unicode linguistic case folding.

Execution calls an explicitly injected `CommandPaletteState::Dispatch` function
with the application's actual Action. Its bool result means accepted, not
completed. Rejection keeps the panel open and displays an error. The component
does not replace execution with a returned command-name string.

When the dispatcher targets the same View that is currently processing input,
post to the existing `Dispatcher` and drain after `View::dispatch` returns:

```cpp
cx::gpui::Dispatcher jobs(64);
view.update([&](Model& model) {
    model.palette.set_dispatch([&](const cx::gpui::Action& action) {
        return jobs.post([&view, action] { (void)view.dispatch_action(action); });
    });
});
// Host loop: deliver input, then drain on the owner thread.
(void)jobs.run_pending(64);
```

This uses the existing application Action handlers and preserves typed payloads
without violating View's event/render reentry boundary. The host owns the View and
dispatcher lifetimes and supplies normal `KeyBinding`s for opening the palette.
`examples/gpui-declarative/command_palette.cpp` is a complete local Window/Renderer
application: Ctrl+Enter opens the panel, accepted commands change a counter
through actual View action handlers, and Escape restores the opener's focus.

The component exposes metadata through `accessibility(element, prefix, id)` using
the existing Group, TextInput, Label and Button roles. Applications assign stable
nonzero numeric IDs for their own snapshot, including component descendants.
Pass `accessibility_action` as the existing declarative action factory: query
value changes edit the real field and row activation reaches the same command
dispatcher. Rebuild snapshots after layout/filter/state changes. This reuses the
existing accessibility model and adds no new operating-system bridge.

`tests/gpui_command_palette_element.cpp` contains actual Scene/ElementTree/View,
TextField filtering, keyboard/mouse, focus restoration, shared-state, limits,
stale-click, full-dispatcher, typed Action and accessibility cases. These sources
and the native application were written without compiling or executing them.
