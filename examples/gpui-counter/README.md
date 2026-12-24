# GPUI counter

A small standalone C++23 example that opens its own resizable window and draws a counter through the GPUI scene and renderer APIs. Click **+** or **-** to change the count; the controls reposition when the window is resized.

The repository integration can expose this example as the CMake target `cx-gpui-counter`. Build that target with the project’s normal CMake workflow, then run the resulting executable. This example does not use markup and does not launch another demo.

The example is scoped to window creation, event polling, basic pointer hit testing, scene construction, and rendering. It is intended as a compact API usage sample, not a full widget system.