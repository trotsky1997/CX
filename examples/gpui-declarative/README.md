# Declarative CX GPUI counter

This example uses the self-owned C++ GPUI element/view API. A persistent `Counter` builds a fresh element tree only after explicit notification. The tree is laid out, painted into the existing `Scene`, and consumed by the platform `Renderer`. Pointer input and focused key actions go back through that same tree.

The C++ executable entry is `counter.cpp`. `counter.cpp2` is an alternate Cpp2 entry calling the same C++ view and application implementation through Cpp1 interoperability; it does not introduce a separate Cpp2 UI runtime or generated DSL.

## Files and linking

- `counter_view.hpp` contains the model, named data actions and declarative element tree.
- `application.hpp` connects the model to the actual `Window`, `Renderer`, `ImageStore` and `PlatformEventAdapter` interfaces.
- `counter.cpp` and `counter.cpp2` are alternative mains; include only one in an executable.

The core API is header-only and requires C++20 or newer. The example additionally links the platform implementation already used by CX GPUI: on Windows, the Win32 window/Direct2D renderer and their existing system libraries; on Linux, the X11 window/renderer and X11 library. Root build and package source registration are owned by the integration entry point. This directory does not supply a second window or renderer backend.

No build or execution was performed while adding these sources.

## Interaction

Click Increment or Reset. Tab and Shift+Tab traverse enabled focusable controls. Enter or Space activates the focused button. Ctrl+Enter dispatches `counter.increment`; Ctrl+Backspace dispatches `counter.reset`. The two named actions use the same model update paths as programmatic action dispatch, and their handlers call `Context<Counter>::notify()`.

Hover/focus/pressed paint states redraw the cached tree. A notified rebuild retains focus and an in-flight press by explicit element id. The application schedules window redraw from `on_invalidate`; the callback does not render reentrantly.

## Design scope

The architecture reference is [GPUI](https://gpui.rs/), especially its [Views and Elements](https://gpui.rs/docs/concepts/views-and-elements/) and [Actions and Key Bindings](https://gpui.rs/docs/concepts/actions/) documentation: persistent view state builds elements, notification requests rebuilding, and actions route along the focus path. CX's public API and implementation here are C++ and independently implemented.

See `docs/gpui-declarative.md` for API details, unit sources and the first-stage limits: single-line key bindings over the existing normalized key enum, named contexts, single-axis flex, fallback text measurement and no shared GPU/hardware-renderer claim.
