# Owning ComboBox and Select

Choice_view.hpp owns labeled theme items with stable IDs, values and enabled
state. Main.cpp uses the actual ComboBoxView, ElementTree/Scene input
path, filtering, Enter commit, owning selection callback and Dispatcher
update. It creates no platform window.

The menu is a normal layout menu below its trigger. A window host forwards
InputEvent values, draws its current viewport and uses on_invalidate to
request another frame. Give the inline control enough layout height for
its configured visible rows. Search state uses the existing bounded
single-line TextField.

Down/Up open and navigate; disabled entries are skipped. Enter commits,
Escape cancels without changing the selected ID, and focus leaving the
component closes it. Internal trigger/query/option focus changes retain
the menu. Selection payloads own the chosen label/value.

For a non-editable Select use select_view or select_element; they reuse
the same state with the search input hidden.

This example and the unit source were written without building or running
an application.
