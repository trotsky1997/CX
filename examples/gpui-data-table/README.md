# Declarative GPUI data table

The reusable table_view.hpp constructs an owned inventory table with column
widths and stable row IDs. Main.cpp uses the normal DataTableView,
ElementTree and Scene path, a typed sort action, and the existing UI-owner
Dispatcher for selection and focus. It creates no platform window.

A normal GPUI window host forwards InputEvent values to View::dispatch,
draws the Scene for its viewport, and uses on_invalidate to request a frame.
The body reports its actual layout height; if this changes the model's
visible range, a following frame builds that range.

Click or Enter/Space on a header toggles its existing lexical column sort.
Click a row to select it. Up/Down and Home/End navigate by the current row
order and reveal the selected row. Escape clears selection. Wheel deltas
use the same logical-pixel convention as the existing GPUI scroll models.

Programmatic model updates use View::update or Context::post and explicitly
notify. Rows are owned and normalized to the column count; duplicate IDs
are rejected without replacing the current component data.

This example and the accompanying unit source were written without
building or running them.
