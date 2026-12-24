# Command palette application focus

The normal CommandPaletteElement now records its actual laid-out bounds.
Hosts can call observe_outside(Context, InputEvent) from their root capture
listener; it closes an outside left click without consuming that click or
returning focus away from the clicked control. Query and result focus moving
outside the palette also closes without stealing the new target.

Tab traversal can focus an enabled result row. That row highlights the actual
command, so subsequent Enter executes that result rather than another selected
row. Query/registry revisions still invalidate stale row gestures, and now
request focus on the new query during the next normal render. This keeps
removed old result rows from being mistaken for application/window blur.
Existing deferred Dispatcher dispatch remains supported.

CommandPaletteElement::accessibility_lookup(prefix, base) provides an owning
metadata snapshot for the root, query, status/empty labels and every declared
command's row/title/shortcut. Numeric row IDs follow command catalog identity
across query revisions. accessibility_action remains the normal query/command
factory; disabled or currently filtered-out commands reject activation.

CXDBG Materials Workbench consumes this same component. Ctrl+Space or Commands
opens it; its View menu also has Commands. The palette contains actual Dock
panel actions, loaded-source preview, material navigation and bounded recorded
source filters. Both menus and palette call WorkbenchState::apply_action.
Successful commands return focus to the real opened panel, row or editor.
Rejected source preview keeps the palette with an actual error and notification.
Alt+Space opens the menu and leaves the palette; outside click/Tab focus use
the same normal root and focus routes.

The original CXDBG material Viewer also observes outside clicks through this
API. Workbench::accessibility_action composes the palette factory with its
normal splitter and read-only editor action factories.

Source units include real View result focus/Enter, outside focus and pointer,
query replacement while a result owns focus, owning metadata and Workbench
command/AX execution. No compilation or test execution was performed.
