# Declarative GPUI Slider

`cx/gpui/slider.hpp` supplies a horizontal `Slider` on the actual declarative
`Element`, `ElementTree`, `FocusManager`, `Scene` and `View` path. Keep the binding
in the view model so rebuilding elements retains its shared value and drag state.

```cpp
struct VolumeView {
    cx::gpui::Slider volume{{0, 100, 5}, 25};
    double changed = 25;

    cx::gpui::Element render(cx::gpui::Context<VolumeView>& context) {
        return volume.render(context, "volume", [](VolumeView& model, double value) {
            model.changed = value;
        });
    }
};
```

`SliderRange` declares finite `minimum`, `maximum` and positive `step`. Values
clamp to the declared endpoints and snap to steps anchored at the minimum; the
maximum remains reachable when the final interval is shorter than one full
step. Equal endpoints form a fixed-value control. Invalid ordering, nonfinite
values, zero/negative steps and unrepresentable range/step arithmetic produce
explicit configuration errors. A setter that leaves the value unchanged emits
no change callback. Programmatic model updates call `Context::notify()` as with
other GPUI state; handled user changes notify through the render binding.

The custom element emits real Scene rectangles for the track, filled interval
and rounded thumb. `SliderStyle` controls their colors and dimensions. Focus is
drawn through the existing element focus border. `set_enabled(false)` disables
the control and its interaction; the next notified rebuild removes it from
enabled focus traversal.

A left-button track press sets the nearest bounded value. A thumb press preserves
the grab offset, so grabbing its edge does not jump the thumb. Captured movement
continues outside the element bounds, clamps at range endpoints and releases on
left-button up. Focused arrows adjust one step; Home/End select endpoints.
Unmodified repeated arrow events continue stepping. Modified shortcuts and Tab
remain available to the surrounding application.

`Element::pointer_capture(true)` is an explicit property independent of click
activation or tab focus. Existing `on_click` press/release behavior is retained.
Capture owners require stable explicit element IDs. Their ID is preserved by the
actual View rebuild/interaction restoration path. The appended
`PointerEvent::Kind::cancel` is sent when an explicit owner is cancelled; window
blur handlers call `View::cancel_pointer()`. A rebuild that removes or disables
the owner cancels its old retained drag binding, preventing a later hover from
resuming stale movement. The Windows window backend already supplies native
mouse capture; the element layer controls which local element receives events.

The control also uses the existing accessibility model. `Slider::accessibility`
creates `ElementAccessibilityMetadata` with the real Slider role, current value
and `SliderSetValue` action name. Pass `slider_accessibility_action` to
`dispatch_element_accessibility_action` as its action factory. Focus/value
requests then use the same laid-out ElementTree and finite bounded setter.
Rebuild the accessibility snapshot after layout or state changes as required by
that API. This adds no new operating-system accessibility bridge and does not
invent min/max provider properties absent from the existing node model.

`tests/gpui_slider.cpp` contains source cases for actual Scene commands, range and
step behavior, focus/key dispatch, out-of-bounds capture, rebuilds, cancellation,
ordinary click compatibility and accessibility value actions. The native example
`examples/gpui-declarative/slider.cpp` opens the real Window/Renderer, translates
platform input and draws the same View. The implementation, unit sources and
example were added without compiling or running them.
