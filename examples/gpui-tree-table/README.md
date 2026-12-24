# GPUI debugger variable tree table

The headless example owns a three-column hierarchy of debugger variables,
expands an object with real Right-key routing, selects its first member, and
updates that member through a Dispatcher callback with explicit notification.
It uses the normal ElementTree/Scene path and creates no platform window.

TreeTableState reuses TreeModel hierarchy and DataTableState columns, selection
and virtual rows. The same Element can be rendered inside an IDE DockPanel by
forwarding its on_changed event to DockPanelContext::notify.

This example and its CMake target are source-only in this development pass.
