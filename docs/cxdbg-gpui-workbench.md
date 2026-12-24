# CXDBG native materials workbench

src/cxdbg_gpui_workbench.hpp/.cpp introduces an actual CXDBG application View
over DebugMaterials. It retains the existing material viewer and reuses the
normal loader and existing ClearFilter/FilterRecordedSource typed actions.
The optional native entry is examples/gpui-debug-workbench/main.cpp.

WorkbenchState owns the loaded material snapshot. The left TreeTable groups
recorded sources under their actual units; selecting a unit or source projects
matching original rows into the center DataTable. Row IDs remain tied to the
original DebugMaterials line index across filtering/sorting. Selecting a row
updates real offset/length/source/line/column properties and the location
breadcrumb. Material parser issues appear in the bottom pane. Source-tree
display is bounded by TreeTable capacity; all original line records remain in
the material table and a visible notification reports a truncated source list.

The real DockWorkbench supplies panel close/open/move/active tabs and owned
layout snapshots. Breadcrumb program navigation clears the source filter.
ToastStack displays actual application feedback. Child View/context events
explicitly notify the owning Workbench; native input uses PlatformEventAdapter
and the existing Window/Renderer. There is no new platform drawing backend.

The actual View/Navigate menus and Ctrl+Space command palette share the typed
WorkbenchState::apply_action consumer. They open real panels, filter sources,
select lines and show loaded source, with accepted/rejected command behavior
and explicit focus to the resulting control. Alt+Space opens the View menu.
The root observes outside clicks and the controls handle outside focus/Tab.
Ctrl+F opens loaded source with the actual Find bar. Literal queries have
previous/next, ASCII case and wrap controls; Enter/Shift+Enter navigate from
the query and Alt+Down/Alt+Up navigate while retaining source editor focus.
Escape closes Find and returns to the existing source input identity.
The ordinary Window/PlatformEventAdapter loop also routes owning composition
input to the Find and command query fields. Preedit remains a drawing state
until commit; native wheel events scroll the actual source/table views.
Ctrl+G, Navigate menu and the palette open Go to Line on that same loaded
document. Positive line[:column] input moves the real caret and reveals it,
with visible bounds errors and explicit source input focus on acceptance.
Navigation columns count supported grapheme clusters; recorded debug columns
continue to be displayed as recorded.
The native entry explicitly binds its Window clipboard provider to the
source, Find, line and command query controls. Source Ctrl+C copies selected
text. In recorded lines, Ctrl+C copies the original selected record as JSON
and Ctrl+Shift+C copies the recorded location. Edit menu and palette use
those same actions; failures remain visible in application status/toasts.

Source content is a separate deliberate host input:
provide_source(recorded_identity, owned_text, error) accepts bounded UTF-8,
normalizes CRLF and owns the result. show_source opens the read-only editor at
the recorded line when that loaded content contains it. Missing content or an
out-of-range recorded line produces a real error/notification. Recorded source
paths remain opaque identities and are never implicitly opened. The standalone
CLI opens only its explicitly selected program and optional symbol files.
Column metadata is shown as recorded; source selection currently highlights
the full recorded line rather than claiming a target-specific column mapping.

Workbench::accessibility composes root commands/status, Dock/Tab/Split metadata,
the source TreeTable, actual line/property/issue cells, loaded editor text,
breadcrumb and notification nodes in disjoint numeric ID domains.
The Find query, status/options and navigation buttons share the same AX
snapshot and actual read-only source selection.
Hosts retain normal snapshot/action/native-adapter responsibilities.
The Windows native executable now performs that installation itself from the
settled View's retained layout. It refreshes the same MSAA root each frame,
routes actions through the normal View owner/busy boundary and rejects old
or pending frame actions. The X11 native AX bridge remains unsupported.

The view now also accepts an owning LocalDebugSession over the existing native
Engine. Start/pause/continue/stop, actual status/output Dock panels and
F5/F6/Shift+F5 are consumed by the normal native entry; opening a program
configures it and Start performs the explicit launch. The session thread is
the UI owner thread. See cxdbg-gpui-owned-session.md for actual capability,
ownership, pending-state and retained-output boundaries. Attach, source-step
and live variable retrieval are not supplied by this stage.
Unit source includes actual View/Scene/actions and selection projections,
owned source preview, invalid/missing source cases, persisted panel moves,
and complete composed AX data. No compilation or test execution was performed.
