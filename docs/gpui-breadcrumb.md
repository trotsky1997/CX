# Declarative Breadcrumb

BreadcrumbState owns up to 256 path items with stable unique nonzero numeric
IDs, labels, explicit application values and enabled flags. The last item is
the current location. Labels/values are ordinary owned strings; constructing,
painting or activating the component does not access a filesystem or browser.

BreadcrumbElement is styled and composable in a normal Element tree;
BreadcrumbView is a ready Render model with explicit notify/focus handling.
Left/Right move keyboard focus through enabled items without activating.
Home/End choose the first/last enabled item. Enter/Space or pointer activation
chooses the focused item. Choosing an ancestor keeps its owning path prefix
and emits an owning BreadcrumbChanged navigation event to the application.
set_path replaces the trail; invalid/duplicated IDs leave the old trail intact.

BreadcrumbActivate, BreadcrumbFocus and BreadcrumbSetPath route through normal
typed actions. The current location can retain focus without reporting another
navigation. Programmatic updates use the usual Context::notify contract.
on_navigate/on_changed callbacks and raw-host repaint callbacks use owning
event snapshots, including the prefix and selected target value.

accessibility(base) exposes the group, item buttons, labels and separators,
with the current item marked and each target value available. Numeric IDs
derive from item identity, so truncating another item does not renumber a
retained ancestor. AX activation uses the normal button Enter path.

The first stage is a horizontal clipped trail. It does not add an overflow
popup, asynchronous navigation rejection or a file-browser backend.
The example and unit source exercise actual keyboard/action/Scene and AX
activation, disabled items, owning snapshots and invalid path replacement.
No compilation or test execution was performed.
