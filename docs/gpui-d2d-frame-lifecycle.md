# GPUI Direct2D frame and target lifecycle

The normal Windows Renderer now recovers one transient D2DERR_RECREATE_TARGET
inside an ordinary render call. It releases the lost target, creates a fresh
native HWND target and replays the complete already-built Scene at most once.
It does not render the View again or repeat input/model callbacks. Persistent
loss and other native errors remain real render failures.

The actual NativeWindow handle is used to open the renderer, on the window's
UI thread. Target creation lets Direct2D select its native HWND pixel format.
The target uses 96 DPI because the existing Scene renderer explicitly scales
logical positions, lengths and font sizes into target pixels. That explicit
scale is applied once; image bitmaps retain explicit 96-DPI pixel data and
the existing straight-RGBA to premultiplied-BGRA conversion.

DirectWrite now paints a text layout at the Scene run's origin with soft
wrapping disabled. Scene/Element clips determine the visible region, including
scrolled text. Text origins outside the viewport no longer create a reversed
layout rectangle. Explicit line breaks and DirectWrite font behavior remain.
This does not replace the existing Core fallback metrics with full shaping
metrics for editor carets.

An owned DrawScope closes every native clip and EndDraw even when a native
resource allocation, text conversion or exception interrupts a command.
An invalid command is still rejected; closing its frame does not claim a
successful complete Scene. The next ordinary frame can use the same renderer.
Zero-sized viewports suspend drawing without submitting a frame or resizing a
native target to zero, and a later nonzero viewport resumes normally.

Renderer::discard_resources explicitly releases the current D2D target while
retaining the device-independent factories and CPU Scene/image data. The next
ordinary render recreates it. Renderer::resource_state reports actual target
generation, successful complete Scene count, frames recovered by target
recreation, current pixel dimensions, the last successful nonzero resize's
scale, target readiness and suspension. Discarded targets report no ready
target or pixel storage. GLX and software X11 currently return no such native
state and explicitly reject this D2D-specific discard operation.

The CXDBG Workbench and owned-image native consumers now use logical size and
scale from both resize and DPI events. The renderer does not alter process or
thread DPI awareness. An embedding DPI-aware host remains responsible for
its native awareness policy; the reported scale is consumed consistently.

The Windows cx-gpui-d2d-lifecycle-example draws a real View with owned image,
text and nested clips. Its button/Space command discards the actual target,
and the normal event/draw loop rebuilds the device resources and displays the
new native generation. The normal Workbench renderer automatically benefits
from transient target-loss recovery without an extra user flow.

The optional gpui-d2d-resources unit source creates its own Window and real
Renderer, submits View Scenes at different logical sizes/scales, discards and
recreates targets, retains image pixels through a Scene after its View closes,
suspends/resumes zero-size drawing and submits an invalid clipped text frame
followed by a valid frame. It skips with code 77 when the native window or
renderer cannot be opened. No target-loss injection, fake presentation result,
pixel comparison or alternate-renderer comparison is used.

This implementation, native example and unit source were written without
compiling, opening windows, drawing frames or executing tests.
