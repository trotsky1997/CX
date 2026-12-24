# GPUI workbench

This headless example builds an IDE workspace with a source editor in the center,
files on the left, debugger variables on the right and a console below the editor.
Breakpoints start closed and can be reopened using the generated control.

The example sends real text input through the normal ElementTree, moves the
variables panel with a typed action, opens breakpoints, and restores an owning
layout snapshot using a Dispatcher callback and explicit Context::notify.
Each panel keeps its content model while closed, inactive or moved.

The same DockWorkbench render model can be hosted by the normal native GPUI
window/Scene path. This example does not create a platform window.

The source is provided without build or test execution in this development pass.
