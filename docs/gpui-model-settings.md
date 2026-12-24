# Owning Cap'n Proto models in GPUI

Include cx/gpui_model.hpp and link CX::GPUIModel, or depend on the optional
cx-gpui-model native package. This header-based integration adds cx-model's
dynamic schema library. The normal cx/gpui.hpp header and cx.gpui module
continue to expose GPUI without requiring the model library. They now
expose ReactiveTableModel, AssetSceneResources and render_cpu_scene_rgba.

CapnpDataBinding owns a copy of an ordinary message, a LayoutDocument, root
type name and selected field/list path. Its initial_error reports missing,
invalid or unsupported selections. Non-null Text/enum, Bool, integer and
floating scalar values can be edited through edit. Numeric conversion
requires a complete finite value; dynamic patch enforces the actual schema
range and enum names. The error includes the selected schema path.

Returned ModelBinding objects retain both the message and its observable
State after the original CapnpDataBinding is destroyed. ModelBinding.load
uses the same dynamic patch operation and produces one state notification
after a successful change. Subscribe to state for observation and use edit
or binding.load for changes; assigning State directly is not a wire-message
edit. Message views borrow the current owner and are invalidated by the
next edit. Copy bytes when an independent long-lived message is needed.

CapnpSettingsModel::create accepts explicitly supplied bytes, a layout, a
root and between 1 and 64 CapnpSetting descriptors. Each descriptor owns an
ID, label and path. Paths are distinct and bounded to 32 components. The
model owns its complete message, SettingsFormState, committed table rows and
ReactiveTableModel subscription. The first stage accepts non-null scalar
fields; editable strings must fit single-line UTF-8 and the 64 KiB per-field
budget. Boolean fields use actual checkbox editors. Numeric and enum values
use text editors backed by schema conversion.

The form applies every field to a private candidate message. A failure in
a later field discards all preceding candidate patches. Only a complete
accepted message replaces the model, increments its revision and publishes
committed rows. Stable field IDs retain table selection and sorting. Fields
outside the selection remain schema-visible members of the message.
As specified by dynamic::patch, unknown wire fields from a newer schema are
not preserved by its owning decode/re-encode operation.

CapnpSettingsView composes the actual settings editors and DataTableElement,
with an optional owning image, save button, error/status display and complete
accessibility metadata. Normal typed SettingsSet, SettingsApply and
SettingsRevert actions work at the view root and through focused editors.
CapnpSettingsSave invokes an explicitly supplied on_save callback only after
pending edits have been applied or reverted. The callback receives borrowed
message bytes synchronously; it decides storage and returns an optional
error. The view does not open or write a file itself.

ReactiveTableModel subscribes to an owning State and replaces projected rows
by stable IDs. An optional caller edit handler can accept or reject a cell
commit. The default DataTableElement cells remain read-only. Disconnect
ends live updates and edits; previously acquired table states retain their
last usable selection/sort snapshot. UI-thread ownership follows State,
DataTableState and View. External model changes require the owning
application's normal Context::notify; the settings view already notifies
after its dispatched edits.

AssetSceneResources resolves only named assets in an already-owned
AssetPack. Images retain store leases through Scene snapshots. Font
descriptors are owned metadata; draw_text does not install a font family.
image_snapshot sends a named image through an actual image Scene into an
owning RGBA Image. It can be retained or installed in an OwnedImage for the
ordinary native renderer.

render_cpu_scene_rgba handles clips, square rectangles, nearest-neighbor
images, opacity and straight-alpha source-over composition. Output is
top-down tightly packed RGBA8 and coordinates are output pixels. It rejects
text and rounded rectangles. Failure preserves the caller's previous Image.
The default budget is 16 Mi pixels / 64 MiB RGBA and can be explicitly
bounded with pixel_limit. It neither silently drops unsupported commands nor
claims a platform font renderer.

Registered source tests cover actual schema/message creation, scalar
conversion/range failures, retained ModelBinding lifetime, State-to-table
updates and edits, asset/Scene ownership, CPU clip/alpha output, bounded
allocation, normal settings View actions, failed transaction rollback and
successful commit/save paths. No build, application or test was executed for
this batch.
