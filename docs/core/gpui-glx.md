# GPUI GLX renderer

The optional Linux GLX backend implements the existing `Renderer` interface in
`support/cx/gpui/renderer_glx.cpp`. A platform build selects this source instead
of `renderer_x11.cpp`; both define the same Renderer symbols and must not be
compiled into one target. Link X11 and OpenGL/GLX. The active backend reports
`x11-glx-legacy`.

The renderer borrows the X11 display and window supplied by `NativeWindow`.
It creates a GLX context against that window's actual X visual and never opens
or controls another window. The caller must keep the window and display alive
until renderer destruction and use the renderer on the owning UI thread.
Context and texture resources are released while the context is current.

It draws the requested background, filled rectangles with polygonal rounded
corners, nested rectangular clips via the GL scissor test, and RGBA images with
linear sampling, opacity and standard source-alpha blending. Logical coordinates
are multiplied by `RenderOptions::scale`; each render resets the viewport and
projection to the supplied logical size, so resize and DPI changes take effect
on the next render. Rendering uses compatibility-profile immediate mode and
uploads each referenced image on each frame for simple, bounded implementation.

Text uses X core font `fixed` converted to GL display lists. Only printable
single-byte ASCII (U+0020 through U+007E) and positive finite sizes are supported.
Other bytes, including UTF-8 multibyte text, fail the render call with an error;
there is no shaping, Unicode coverage claim, or fallback. Backend selection does
not claim hardware acceleration: Mesa software GL is valid.

The optional functional source `tests/gpui_glx_renderer.cpp` returns 77 when
DISPLAY or a GLX context/font is unavailable. It exercises actual drawing,
clipping, rounded rectangles, and supported text in a small owned X11 window.

CMake option `CX_ENABLE_GPUI=ON` with `CX_GPUI_GLX=ON` selects and links the optional GLX backend; the normal Linux GPUI configuration continues using X11.
