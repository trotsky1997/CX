# Owned declarative split panes

Panes_view.hpp owns two content models through SplitPane::own_view and
constructs the current SplitView geometry model with minima and divider
width. Main.cpp is a headless application entry using the actual
View/ElementTree/Scene path, normal pointer capture and drag, keyboard
resize, and a Dispatcher update that changes orientation.

A normal GPUI window host can keep the same View, forward its InputEvent
values and request redraw through on_invalidate. Divider IDs are stable
across rebuilds, so a resize frame preserves the in-progress capture.
Content elements remain ordinary nodes within the same parent tree.

Horizontal splits use Left/Right; vertical splits use Up/Down. Shift
uses a larger step. Home/End move to the model's allowed bounds.
Enter/Space toggle the first pane when collapse is enabled. Programmatic
changes use View::update or Context::post and explicitly notify.

The component uses the existing two-pane model. Larger application
arrangements may compose multiple components and their owner-context
listeners; no new N-pane geometry solver is introduced.

No build, application or test was executed while writing the example.
