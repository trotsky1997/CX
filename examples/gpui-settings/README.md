# GPUI settings form

The headless example presents compiler path, backend selection and format-on-save
settings through the normal SettingsForm View. Draft changes are explicit typed
actions; Apply passes an owning snapshot to the application's handler. The
example stores that snapshot in memory and performs no file I/O.

TextField, Checkbox and ComboBox are the existing GPUI controls. A form can also
be embedded using SettingsFormElement and forwarding on_changed to its owner's
Context or DockPanelContext.

The source and CMake target are registered without compilation or execution.
