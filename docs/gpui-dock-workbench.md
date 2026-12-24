# Declarative Dock / Workbench

Include support/cx/gpui/dock_workbench_element.hpp. DockWorkbenchState owns the
panel catalog, four TabViewState models and three SplitViewState models.
DockWorkbench is a normal Render model for View<DockWorkbench>.

The first usable layout has left, center, right and bottom regions. The bottom
region sits below the editor; the right region spans editor and bottom. Empty
side/bottom regions leave the layout, while the center remains usable when empty.
The existing SplitView controls provide pointer capture, divider dragging,
keyboard adjustment and minimum-size behavior. Region visibility uses panel
open/close rather than first-pane collapse.

## Register content and notify

    auto dock = std::make_shared<DockWorkbenchState>();
    dock->register_panel(DockPanel("editor.main", "main.cpp",
        [editor](const DockPanelContext& cx) {
            auto field = TextEditorElement("source", editor, "Source");
            field.on_changed([cx](const TextEditorChanged&, EventContext&) {
                cx.notify();
            });
            return field.render();
        }), DockRegion::center);
    View<DockWorkbench> view(DockWorkbench("ide", dock));

Panel IDs use an ASCII letter or underscore followed by letters, numbers,
underscore, dot or hyphen, with a maximum of 128 bytes. The workbench owns up to
256 registered panels. IDs are application identity, independent of a region's
native tab ID. Content model captures and DockPanel::own_view retain ownership
while a panel is closed or inactive.

DockPanelContext::notify requests the containing View's next frame.
request_focus(element_id) also activates the currently open panel before the
next frame's focus request. Saved child contexts have weak workbench/View
ownership; notifications from closed panels do not reopen them. Normal
programmatic workbench changes still use View::update with Context::notify,
or Context::post through the existing Dispatcher.

## Actions and controls

DockOpenPanel, DockClosePanel, DockMovePanel and DockActivatePanel route through
the normal ElementTree and can be used by application menus or key bindings.
An empty close/move action ID chooses the globally active panel. Tab clicks,
tab keyboard navigation and content input update that active panel.

The generated controls include closable tab accessories, move-to-region and
close-active buttons, and reopen buttons for closed panels. Fixed panels reject
close operations. Closing the active tab uses the existing Tabs MRU selection.
Moves preserve panel content and pinned state. Reorder indices have Tabs'
existing pinned/unpinned group-relative meaning. A move focuses its new header;
content renderers keep their own stable element IDs.

## Persist and restore

    std::string saved = serialize_dock_layout(dock->snapshot());
    std::string error;
    if (!dock->restore(saved, error)) {
        // Report the owning error string to the application.
    }

The version-one snapshot owns region order, pinned flags, active tabs, the
globally active panel, closed-panel destinations and divider geometry. The
bounded text reader accepts at most 64 KiB and at most 256 panel records.
It does not perform file I/O or load executable content. Register panel
renderers before restoring a saved layout; unknown, duplicated or fixed closed
panels, invalid active references and invalid dimensions return an error.
Replacement tab/split models are prepared before the live layout changes.
Registered closable panels omitted from an older snapshot start closed at
their registered home region. Transient drag/capture/focus and content state
are not layout data; the application persists document/debug state separately.

## Accessibility and scope

DockWorkbenchElement::accessibility (or the ready model's method) supplies the
generated tab, tab-panel, close/open/move controls and Splitter metadata.
Pass normal child-component metadata as fallback for explicitly named content
descendants. Keep each component's numeric ID domain disjoint. Splitter value
changes use split_view_accessibility_action. Rebuild snapshots after layout,
focus or state changes, as for other Element components.

This stage provides four practical IDE regions and explicit region moves.
It does not add floating native windows, pointer drag docking, arbitrary
recursive split-tree editing or an OS-native docking backend.

Source units cover actual Scene/layout and input routing, close/reopen/move
controls, native divider capture and keys, persistence and rejected restores,
owned editor state and parent notification, and accessibility actions.
No compilation or test execution was performed for this change.
