# CX Model Preferences

The native application uses GPUI's ordinary Window, PlatformEventAdapter,
View, ElementTree, Scene and Renderer. Preferences are an owned ordinary
Cap'n Proto message. The left pane edits selected scalar fields; Apply
atomically updates the message and the right pane's reactive table.
Rejected values show their schema field path and preserve the previous
message. Revert restores the last applied form values.

The embedded image is explicitly loaded from an AssetPack, rendered by the
CPU scene renderer into owned RGBA pixels, retained as an OwnedImage and
painted by the ordinary platform renderer. The pack and temporary input
pixels do not have to outlive the frame resource.

Available source targets:

- CMake: cx-gpui-model-settings-native, with CX_ENABLE_GPUI enabled.
- CMake: cx-gpui-model-settings-example, a headless View/action/Scene consumer.
- Native workspace package: cx-gpui-model-settings.
- Native workspace package: cx-gpui-model-settings-headless.

The native executable accepts:

    gpui-model-settings [--input message.capnpbin] [--output chosen.capnpbin]

Without an input path it creates the schema's initial message in memory.
An explicit input must be an ordinary unpacked message using the Preferences
schema in application.hpp and contain at most 8 MiB. The four selected fields
are compiler, jobs, formatOnSave and scale. The workspace field remains in
the message but is absent from the editable field selection.

Supplying --output enables Save applied. Saving runs only after that button
is activated and only when pending edits have been applied or reverted.
It writes to the chosen output path directly; it does not provide atomic
filesystem replacement, automatic saving or background synchronization.
Read/write errors are returned or displayed. No directory is selected
implicitly and no asset or message is discovered by scanning.

The headless executable sends typed SettingsSet and SettingsApply actions
through the ordinary View dispatcher, draws the resulting Scene and reports
owned message/preview sizes. It does not pretend that the CPU rasterizer
supports the text-bearing complete preferences Scene: the CPU output is the
explicit image-only preview.

This batch provides source and registered test targets. It has not been
compiled, run or tested.
