# Declarative data table

DataTableState owns DataTableModel, which already owns column titles,
column widths, row IDs and string cells. DataTableElement is a styled
RenderOnce component, and DataTableView is a ready Render/Context model.
The free data_table_element function supports composition inside an
application's existing render function.

    auto state = std::make_shared<cx::gpui::DataTableState>(
        std::vector<cx::gpui::DataTableColumn>{{"Name", 160}, {"Group", 100}},
        std::vector<cx::gpui::DataTableRow>{{1, {"Ada", "A"}}, {2, {"Bo", "B"}}});
    cx::gpui::View<cx::gpui::DataTableView> table(
        cx::gpui::DataTableView("people", state));

The component rejects duplicate IDs before constructing or replacing its
data. A failed replacement leaves the current rows and selection intact.
Accepted rows use the model's existing normalization: missing cells are
empty and excess cells are removed. Selection survives replacement only
when its row ID remains present.

## Interaction and sorting

Rows and headers are ordinary keyed elements in the current ElementTree.
Clicking a row selects its stable ID; Enter/Space uses the same existing
click route. Up/Down, Home/End and Escape provide selection navigation,
reveal the selected row and clear selection. Selection changes explicitly
notify the ready DataTableView and request the selected row's focus.

Click or keyboard activation on a header toggles ascending/descending
sorting through DataTableModel::sort_by_column. This is the existing
lexical string ordering, including the model's row-ID tie ordering.
It does not provide numeric, locale or custom-comparator sorting.
Sorting preserves the selected ID and reveals its new position. Column
resize uses the model's declared minimum/maximum widths.

DataTableSelectRow, DataTableSort and DataTableMoveSelection are typed
local actions for application menus and KeyBinding values. The local
key context is DataTable. Programmatic set_rows/select/sort/resize calls
use the normal explicit Context::notify contract, including work posted
through Context::post to the existing Dispatcher.

## Actual virtual layout

The visible interval comes from the existing VirtualListModel, including
overscan. Only those rows and cells become Element nodes. The current
body height is reported from its real arranged viewport. A changed height
notifies the View so a subsequent frame builds the new visible interval.
Raw ElementTree hosts rebuild after the state's on_repaint callback.

The visible row group is translated by first-row-top minus scroll offset.
Styled::translate preserves its flow size while ElementTree applies the
position change under the normal parent clip. This keeps a partially
visible first row, ordinary pointer hit testing and fixed column alignment
on the real element path. VirtualListModel now floors the first visible
row and continues to ceil the end of the visible interval.

Wheel deltas add logical pixels following the existing GPUI scroll model
convention. At a scroll boundary the event can propagate to an outer
scroll host. Keyboard navigation uses the existing ensure_visible model
operation. The initial component does not add a horizontal scrollbar,
drag column resize, multi-selection, cell editing or custom cell widgets.
Columns beyond the available width use normal scene clipping.

## Accessibility

The component supplies a nested Table role even when its outer component
is the standalone accessibility window root. Headers expose ColumnHeader
and their current sort direction. Rows expose Row and selected state;
cells expose Cell with the owned string value. Header and row activation
use the same normal keyboard/click route as pointer input.

DataTableAccessibilityIds derives stable generated IDs from the caller's
nonzero base, immutable column count and stable row IDs. Use disjoint base
domains for other components. Arithmetic overflow is reported explicitly.
Sorting does not change row/cell accessibility identity.

After the frame has settled, retain the root used for the layout and pass
the component's accessibility lookup to build_element_accessibility.
The snapshot includes the current virtual range and owns its labels and
values. Rebuild it after data, sort, scroll, viewport or selection changes.
The shared snapshot builder now uses ElementTree::clipped_bounds, so an
overscan row cannot expose a hit region outside the body viewport.

The existing MSAA bridge maps Table, Row, ColumnHeader and Cell, maps row
selected/selectable state, and exposes Select/Sort default actions.
No platform backend was added.

## Source entries

The implementation is header-only in support/cx/gpui/data_table_element.hpp.
The new tests/gpui_data_table_element.cpp contains actual View/Scene/layout
paths, owned rows, lexical sort, selection/focus, partial-row scrolling,
viewport changes, row replacement, Dispatcher, accessibility activation,
stable role mappings and clipped hit regions. The example is in
examples/gpui-data-table.

No compilation, unit test, example, application or script was executed
for this implementation.
