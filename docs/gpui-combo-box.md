# Declarative ComboBox / Select

ComboBoxState owns stable-ID options, labels, string values, enabled state,
committed selection and bounded query text. MenuModel supplies the current
filtered navigation and disabled-item skipping. The search field uses the
existing TextField storage, UTF-8 boundaries and input behavior.

    auto state = std::make_shared<cx::gpui::ComboBoxState>(
        41, std::vector<cx::gpui::ComboBoxItem>{
            {1, "Alpha", "a"}, {2, "Beta", "b"}, {3, "Unavailable", "x", false}});
    cx::gpui::View<cx::gpui::ComboBoxView> view(
        cx::gpui::ComboBoxView("choice", state));

ComboBoxElement is a styled RenderOnce component for application render
functions, with on_changed and on_selection_changed Context listeners.
ComboBoxView is a ready Render model that performs selection/open/close
notifications and focus requests. The combo_box_element helper returns
an Element. Select uses the same implementation with search hidden through
select_element or select_view.

## Owning state and filtering

Items have unique IDs and are capped at 4096; replacement rejects duplicate
IDs without changing the current options. A selected ID is retained only
if its enabled item remains present. The selection callback receives an
owned item copy, so its label/value survive later replacement.

Committed selection and current menu highlight are separate. Searching
and navigating do not commit a new value. Reopening clears the query and
highlights the current enabled selection, or the first enabled item.
Filtering performs a substring search over label and value with ASCII
case folding; UTF-8 input remains owned and valid, but full Unicode case
folding or locale search is not claimed.

The query byte budget defaults to 256. Invalid UTF-8, newline input and
oversized query updates are rejected by TextField without replacing the
query. Options keep stable element IDs through filtering and navigation.
Only the configured visible option window is built, and keyboard movement
reveals its highlight within that window.

## Actual element and input path

The trigger, search field, menu, ListBox and options are ordinary nodes
within the current ElementTree. The menu consumes normal layout space
below the trigger; it is not an operating-system popup or an overlay
escaping parent clipping. Its configured visible rows need corresponding
space in the host layout.

Click or Enter/Space on the trigger toggles the menu. Down/Up open or
navigate the MenuModel, skipping disabled options. Enter commits an
enabled highlight; Escape cancels the menu without changing selection.
An option can also be clicked or activated with Enter/Space. Home/End
use menu edges outside the query input; within the query they retain
normal text caret behavior.

The ready View requests query focus when opened or filtered, and trigger
focus after commit/cancel. Internal trigger/query/option moves keep the
menu open. Focus leaving the component, window blur or view destruction
closes it without stealing the new focus. Inline layout does not install
a global outside-click capture; a host can explicitly close the control
for its other dismissal policy.

FocusEvent now owns related_target. ElementTree supplies the counterpart
ID, including successful View tree handoff, so a local control can
distinguish its internal move from actual loss of focus.

ComboBoxOpen, ComboBoxClose, ComboBoxChoose and ComboBoxSetQuery are typed
local actions. Programmatic state changes use View::update or
Context::post through the existing Dispatcher and explicitly notify.
The ordinary focus manager remains in use rather than a separate
roving-tabindex or native popup focus subsystem.

## Accessibility

The trigger exposes ComboBox, expanded state and its committed label.
The menu exposes ListBox; options expose Option, selected state, enabled
state and their owned values. Search exposes TextInput with a value
change action. Trigger and option activation reuse the same keyboard/
click route as ordinary input.

Use the component's accessibility lookup with an application-assigned
nonzero base. ComboBoxAccessibilityIds keeps numeric option identity
derived from the stable option ID, with arithmetic overflow reported.
Retain the root corresponding to the current layout and rebuild snapshots
after filtering, selection, focus or open/close changes. Pass
combo_box_accessibility_action for query value-change requests.

The existing MSAA bridge maps ComboBox, ListBox and ListItem roles,
expanded/collapsed state, option selection and normal default actions.
This stage does not add a new platform backend or an active-descendant
relation beyond the current snapshot roles and actual focus.

## Source entries

The component is header-only in support/cx/gpui/combo_box_element.hpp.
Tests/gpui_combo_box_element.cpp writes actual View input and Scene
paths, owned callbacks/options, filter/disabled/navigation behavior,
windowed stable IDs, internal/external focus, Select and accessibility
actions. The headless usage source is examples/gpui-combo-box.

No build, unit test, example, application or native UI operation was
executed while implementing this component.
