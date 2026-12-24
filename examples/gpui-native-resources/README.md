# Native GPUI resource application

The CX workspace member cx-gpui-native-resources declares its default theme as a native resource output and opts into the managed resources directory beside its executable. A normal native build/run stages that declared theme after linking. With no file argument, the application opens resources/themes/default.json beside its executable into its own CXAP asset pack, reads the pack back into owned storage, decodes the colors with cx-model's JSON API and presents a GPUI window.

The ordinary workspace entry is cx run -p cx-gpui-native-resources. Append -- --headless to compose the same scene and print its command count without opening a window. An explicit local theme path remains accepted as the first application argument, with optional --headless after it. The build report records the source and staged destination; no theme is fetched from the network. These commands describe the source entry and were not executed during implementation.
