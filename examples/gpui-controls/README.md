# GPUI value controls

The headless example owns a NumberField and ProgressElement in a normal View,
sends a real Up key to the number field and updates progress through explicit
Context notification. A second normal View<ColorPickerElement> adjusts an RGBA
channel through the existing Slider input path.

Public access is available through cx/gpui.hpp and the cx.gpui module.
NumberField exposes number_field_accessibility_action for finite numeric value
requests; ColorPickerElement uses slider_accessibility_action for channel
sliders. Progress has a noninteractive ProgressBar accessibility node with an
absent value while indeterminate. Phase animation is explicitly owner supplied.

The example source and CMake target are registered without build/test execution.
