# SettingsForm

SettingsFormState owns up to 64 typed text, boolean and choice fields, along
with their applied and draft values. SettingsFormElement is composable in the
normal Element tree; SettingsForm is a ready Render model for View<SettingsForm>.
It reuses TextField, Checkbox, ComboBox and ScrollViewport.

Fields own labels, sections, descriptions, required/read-only flags and optional
application constraints. Text is single-line UTF-8 with an explicit byte limit
up to 64 KiB. Choice fields own normal ComboBoxItem values with IDs in 1..4096;
ID zero represents no selection. Disabled choices cannot be selected.

State::set updates only the draft and the corresponding retained control.
snapshot() owns draft entries, and snapshot(false) owns applied entries.
SettingsSet, SettingsApply and SettingsRevert are typed normal actions.
Text/checkbox/choice input explicitly notifies the containing View. Form
scrolling and focus reveal use ScrollViewport; active ComboBox menus remain
inline layout menus.

Apply first gathers required/custom field issues. If all fields pass, an optional
on_apply callback receives an owning snapshot and can return an owning error.
Only a successful callback commits all draft values. Failed constraints or
persistence retain the draft and previous applied values. Revert restores all
retained controls from applied values and clears issues/errors. This component
does not select or write a configuration file, invoke a compiler or alter any
external setting on its own.

accessibility(base) provides normal Group/TextInput/Checkbox/ComboBox/button
metadata. Checkbox and Apply/Revert controls use normal activation; ComboBox
query writes use combo_box_accessibility_action when requested by a host.
The application can use SettingsSet for typed text/choice programmatic edits.

The first stage does not provide numeric/range/secret/file-picker field types,
asynchronous validators or automatic schema/configuration serialization.
The settings example uses real actions and in-memory Apply. Unit source covers
owned applied/draft snapshots, rejected Apply and persistence errors, actual
text/checkbox/choice input, focus reveal/scroll, and AX activation.
No compilation or tests were executed for this change.
