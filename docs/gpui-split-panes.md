# Declarative SplitView and owned panes

SplitViewState wraps the existing two-pane SplitView model. SplitPane owns
an Element or render closure, and own_view keeps a supplied content model
alive through a shared owner. SplitViewElement is a styled RenderOnce
component. SplitPaneView is a ready Render/Context model, and
split_view_element returns an Element for a larger application's render
function.

    auto state = std::make_shared<cx::gpui::SplitViewState>(
        cx::gpui::SplitPane("Files", cx::gpui::text("First pane")),
        cx::gpui::SplitPane("Document", cx::gpui::text("Second pane")));
    cx::gpui::View<cx::gpui::SplitPaneView> view(
        cx::gpui::SplitPaneView("workspace", state));

Owned content can implement render() or use an explicit render function
taking the model. Interactive content callbacks use the existing owner
Context::listener contract; pane ownership does not create a second View
tree or replace application context ownership. A collapsed first pane
keeps its content owner but does not call its renderer.

## Layout and minimum sizes

The normal ElementTree lays out first pane, divider and second pane along
the model's Axis. Actual content bounds feed back to SplitViewState;
when these differ, the ready View schedules a following frame using the
new model geometry. Both interaction and rendering use SplitView's
first_bounds, divider_bounds, second_bounds and set_extent methods.

The divider width and both pane minima are the model's values. Minima
are retained when the available size can fit them. Undersized views use
the existing model's deterministic nonnegative geometry; the component
does not force overflowing child minima or add another constraint solver.
Root padding and borders use the existing layout's content area.

State APIs set_extent, set_minimums, set_axis and set_divider_width use
the current model. Collapse/restore retains its saved first extent.
Programmatic changes use View::update or Context::post on the existing
Dispatcher and explicitly notify. Raw ElementTree hosts rebuild after
the state's on_repaint callback.

## Pointer and keyboard interaction

The divider is a focusable element with explicit pointer capture and a
stable generated ID from split_view_divider_id. Pointer down uses the
model's begin_drag and grip offset. Moves and release use its drag_to;
cancel releases the model gesture. Rebuilding during resize retains
capture through the ordinary ElementTree interaction restoration.

Left/Right adjust a horizontal split; Up/Down adjust a vertical split.
Shift multiplies the configured pixel step by four. Home and End request
the model's lower and upper bounds. Enter/Space toggle first-pane
collapse when enabled. Dragging a collapsed divider outward expands it
through the same minimum-size rules.

SplitViewSetExtent, SplitViewAdjust and SplitViewToggleFirst are typed
local actions for menus or KeyBinding values. Content and resize events
follow ordinary local routing; content arrow keys do not automatically
resize a parent divider. The ready model requests divider focus after
collapse or replacing pane content.

## Accessibility

The divider exposes a Splitter role, numeric first-pane extent, focus,
value-change and optional collapse activation. The label describes the
divider's orientation; a horizontal side-by-side split has a vertical
divider. The existing MSAA bridge maps the separator role.

Use the component's accessibility lookup with six available, nonzero
application-assigned IDs. Generated pane/divider IDs remain stable across
resize and orientation changes. Retain the root corresponding to the
settled layout and rebuild its accessibility snapshot after geometry,
focus or collapse changes.

Content roots without an explicit ID receive a generated content ID.
Content with its own explicit IDs supplies metadata through the fallback
lookup, using a disjoint ID domain. Collapsed first-pane content is absent
from the current snapshot.

Pass split_view_accessibility_action to the normal
dispatch_element_accessibility_action helper. Finite nonnegative numeric
value requests go through the same set_extent clamping; invalid values
are rejected. Activation uses the same typed collapse/restore action as
keyboard input.

## Source entries and current scope

The header-only implementation is support/cx/gpui/split_view_element.hpp.
Tests/gpui_split_view_element.cpp contains real View/layout/Scene use,
captured drag across rebuilds, minimum bounds, keyboard orientation,
collapse/restore, pane ownership, Dispatcher and accessibility actions.
The headless application source is examples/gpui-split-panes.

Each component has the existing model's two panes. Applications can
compose components for larger arrangements; this stage does not claim a
new simultaneous N-pane solver, docking system or animated resizing.
No platform backend was changed. No build, test or application was run.
