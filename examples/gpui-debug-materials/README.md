# Offline GPUI debug-material viewer

This optional local example presents line ranges returned by `cx::debug::load_debug_materials`. It copies the loader's rows and displays their recorded source path, unit, line/column, offset, length, format, status, and address kind. The filter matches recorded path, unit, or line text; wheel input scrolls and clicking selects a visible row.

The application now composes the real `CommandPaletteElement` with this existing
material model through `View<Viewer>`. Ctrl+Enter opens or closes the panel and
focuses its actual TextField query. Enter and mouse result selection post a real
typed Action to the existing Dispatcher; after input returns, the host drains
that queue through `View::dispatch_action`. Escape dismisses the panel and returns
focus to the material surface without clearing its underlying filter.

Commands call actual existing model operations: clear the material filter, page
forward/backward by eight rows, select the first visible row, or filter using a
recorded source-path string from the loaded dataset. Availability follows the
current model. At most 128 commands are supplied, including up to 124 distinct
recorded sources; all loaded rows remain in the original viewer model and can be
searched through its ordinary filter. The command panel is composed below the
material surface, and the same shared model/query state survives View rebuilds.

With material focus, ordinary typing, Backspace, wheel scrolling and row clicks
retain their existing behavior. Context-scoped Alt+Down/Alt+Up invoke the page
actions, Alt+Home selects the first visible row, and Ctrl+Backspace clears the
material filter. A closed-panel Escape retains the original clear-filter action.

Build this only when the project GPUI support and debug-materials library are enabled. The existing `cxdbg-gpui-material-view` implementation also links `CX::GPUIUtilities` for the actual command-palette component; the optional native application continues to link CXDBG materials and the GPUI Window/Renderer target. The repository's root CMake configuration exposes that target behind opt-in options without changing the default build.

Run with explicit local inputs:

```text
cxdbg-gpui-materials <workspace-root> <program-relative-path> [symbols-relative-path]
```

The existing loader is responsible for workspace confinement and opens only the explicitly supplied program and optional symbols files. Paths embedded in debug data remain displayed data. The viewer does not open recorded source paths, launch or attach to a process, inspect memory, resolve external symbols, access a network, or issue debugger actions. No GUI invocation is required by the synthetic model test source.
The optional native target is `cxdbg-gpui-materials`, enabled with CMake options `CX_ENABLE_GPUI=ON` and `CX_GPUI_DEBUG_MATERIALS=ON`. The example shares the existing CXDBG local file loader and the optional GPUI renderer.

`tests/cxdbg_gpui_material_palette.cpp` contains source cases for actual material
Action payloads/availability, queued palette execution into the same View model,
keyboard opening and focus return, preserved legacy input, bounded source command
lists and translated Scene/capacity handling. The application and these tests
were written without compiling or running them.
