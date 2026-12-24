# Declarative application menus

MenuBarState owns up to 16 named menus and 512 MenuItems with depth at most 16.
It reuses MenuModel for enabled/separator skipping, selection and submenu paths.
MenuBarElement is composable; MenuBarView supplies normal explicit View
notification and focus requests.

Down/Up open a focused header and select an enabled item. Direction keys move
through items, enter/leave submenus and switch top-level headers. Home/End select
the level's first/last enabled item. Enter/Space activate a declared action or
submenu. Escape returns through a submenu and then closes to the opener.
Pointer clicks use the same model path. A Back control provides pointer access
to the parent level. Long levels display a bounded selection window; keyboard
and wheel navigation reveal the selected row.

MenuCommand maps an item action_id to an owning typed Action. Unmapped declared
IDs use the existing MenuActionContext payload and named Action convention.
A caller supplies a bool Dispatch handler. Rejection keeps the menu and selected
row visible with an error; acceptance closes it. Acceptance means the handler
accepted the command, not that unrelated asynchronous work already completed.
Stale submenu rows reject activation after a level replacement.

MenuBarOpen/Close/Activate are ordinary typed actions. A host can use
MenuBarElement::tab_exit(next_id, previous_id) to choose real controls when
leaving an open menu with Tab; otherwise Tab closes to its opener, and the
next ordinary Tab continues the host's traversal. Focus moving outside the
menu scope closes without stealing the new target. For outside pointer
clicks, call state.dismiss_outside(event) from the owning root's capture input
listener and notify when it returns true. That route keeps the underlying click.

AX metadata covers the MenuBar, Menu, MenuItems, labels, separators, checked
state and current selection. Windows uses native menu roles and normal menu
activation. Menus are normal layout content below their header; this stage
does not create an OS popup, overlay surface or global application hook.

CXDBG Workbench now uses this component for its actual View/Navigate menus.
They invoke the existing DockOpenPanel, ClearFilter, SelectLine and ShowSource
consumers through the same typed WorkbenchState::apply_action path. Alt+Space
opens View from the material UI, and Tab exits to actual workspace controls.

Source tests exercise normal View keys, nested focus/return, outside/blur/Tab,
typed and rejected dispatch, long levels and AX activation. The example
contains actual input calls. No compilation or test execution was performed.
