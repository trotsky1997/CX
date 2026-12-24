# Linux Xft text

The X11 GPUI renderer optionally draws UTF-8 text with Xft on its current backbuffer pixmap. Define `CX_GPUI_USE_XFT` when compiling `renderer_x11.cpp` and link the renderer against Xft. The definition must be absent to select the existing X11 font-set path.

## Integration

On Linux, use CMake's `find_package(X11 REQUIRED COMPONENTS Xft)` and link `X11::Xft` to the renderer target. Apply `CX_GPUI_USE_XFT` to that target with `target_compile_definitions`. Keep the existing X11 dependency and platform selection. Xft development headers and libraries, Fontconfig, and a locally available font are required. No fonts are downloaded.

Build `tests/gpui_xft_text.cpp` with the GPUI implementation and Xft linkage when the option is enabled. The test opens and owns a local GPUI window, submits ASCII and non-ASCII text with nested clipping and a non-unit scale, and checks the invalid UTF-8 error path. Exit code 77 means the display or initial font is unavailable. Configure the test runner to treat 77 as skipped. The test does not capture or inspect pixels.

## Rendering behavior

Text positions use the existing X11 baseline convention. The requested logical size multiplied by the render scale is passed to Xft as a pixel size. Fontconfig selects a local sans font. Scene RGBA is passed to Xft, and the active intersected clip is applied to the Xft draw context. Fonts, colors, and the draw context are released by the renderer. Invalid UTF-8, invalid sizes, and Xft resource failures return a render error. Font availability determines which glyphs can be displayed.

Without the definition, text uses the existing `Xutf8DrawString` path with the fixed X11 font set. Rectangle and image rendering, window ownership, and backbuffer presentation remain unchanged. This backend does not add GLX, display discovery, font downloading, or a text shaping engine.
