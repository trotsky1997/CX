# Declarative TabView

TabViewState owns the existing Tabs model and an Element or content renderer
for each stable tab ID. Titles, pinning, ordering and recent-selection
history stay in Tabs. Closing the active tab uses that model's existing
most-recently-active surviving selection. Inactive content stays owned
but is not rendered into the current element tree.

## Elements and views

    auto state = std::make_shared<cx::gpui::TabViewState>();
    auto first = state->open("First", cx::gpui::text("First page").id("first-page"));
    auto second = state->open("Second", cx::gpui::text("Second page").id("second-page"));
    cx::gpui::View<cx::gpui::TabView> view(cx::gpui::TabView("pages", state));

The direct Element overload owns its element value. Open_view accepts an
owned shared content model and calls render() to obtain its Element; an
explicit render function taking the content model is also supported.
This allows noncopyable application models to remain owned while their
elements are rebuilt. The content API renders into the same parent
ElementTree rather than painting an opaque second view tree.

TabViewElement is a RenderOnce component with chainable root style.
The free tab_view_element function returns its Element for composition
inside another application model. Its on_selection_changed listener
can use the enclosing Context::listener and explicitly notify that view.
TabView is a ready Render model that performs this notify/focus handoff
for user-driven selections. Raw ElementTree hosts use the state's
on_repaint callback to request a rebuilt tree.

Programmatic select/open/close/reorder/content changes keep the ordinary
GPUI explicit-notify contract. Use View::update or Context::post on the
existing Dispatcher, then notify. A request_focus for the selected
header can accompany that update. Content render failure uses the
existing View draw boundary and retains the previous successful tree.

## Interaction and layout

The normal element tree contains a horizontal tab bar and the active
panel below it. Stable generated IDs are exposed by tab_view_tab_id and
tab_view_panel_id. Page elements retain their own application IDs.
Only the active page's renderer runs when the declarative tree rebuilds.

Click and Enter/Space activate a header through the same existing click
router. Left/Right cycle active tabs; Home/End select the first/last tab
when a header has focus. Ctrl+Tab and Ctrl+Shift+Tab cycle within the local
TabView, including from its content. Content arrow keys stay on the
content routing path. SelectTab, NextTab and PreviousTab provide typed
local actions; additional key bindings can use the TabView key context.

Each header participates in the ordinary focus manager. This first
component does not introduce a separate roving-tabindex system, drag
reordering or a horizontal scrolling strip. Programmatic pin/reorder
methods retain the existing model's group rules. Header widths can
shrink within the normal layout, and scene clipping remains the normal
ElementTree clipping behavior.

## Accessibility

The generated metadata exposes TabList, Tab and TabPanel roles and the
selected state independently of checkbox state. Element accessibility
activation uses the same header keyboard/click routing. The existing
MSAA bridge maps these roles and tab selected/selectable states and
exposes Select as the tab's default action.

Use TabViewElement::accessibility or TabView::accessibility with a
nonzero, application-assigned base ID. Generated accessibility IDs derive
from stable tab IDs and remain unchanged by reorder or selection.
Assign a disjoint range to user content and provide its metadata through
the fallback lookup. Every participating content element needs its own
explicit Element ID under the normal accessibility snapshot contract.

Retain the same root structure used for layout and call
build_element_accessibility. Rebuild the accessibility snapshot after
selection, layout or focus changes. The metadata lookup captures a
snapshot of generated labels and selection rather than borrowing title
strings from later model mutations.

## Source entries

The production component is header-only in
support/cx/gpui/tab_view_element.hpp. It reuses the current Element,
View/Context, Dispatcher, Tabs, layout and accessibility implementations.
Tests/gpui_tab_view_element.cpp contains actual View/ElementTree/Scene
use, owned inactive pages, selection and keyboard/action/Dispatcher
paths, MRU close/empty/capacity behavior, source accessibility snapshots,
activation, stable IDs, portable MSAA mappings and failed-content frames.

Examples/gpui-tabs contains a reusable notebook model and a normal scene
example. No build, unit test, example or application was executed for
this implementation.
