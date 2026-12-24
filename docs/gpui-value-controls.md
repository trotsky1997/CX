# Number, progress and color controls

The public cx/gpui.hpp aggregate and cx.gpui module expose NumberField,
ProgressElement/ProgressView and ColorPickerElement.

NumberField retains a shared NumberFieldState and the existing TextFieldElement.
Finite committed values clamp to the configured ordered range; Up/Down and spin
buttons use the positive step. Enter and focus loss commit text; malformed text
returns to the last committed value. Draft edits notify the View, and committed
changes invoke the supplied callback. Keep the NumberField binding in the View
model so its value persists across renders. Programmatic changes use the normal
Context::notify rule. NumberFieldState::render requires shared ownership; the
public NumberField binding establishes that ownership.

NumberField::accessibility(key, base, label) assigns four stable IDs to its group,
text input, decrement button and increment button. Numeric accessibility writes
route through number_field_accessibility_action and the same finite-value
setter. Disabled fields reject routed changes.

ProgressElement supports determinate values in [0, 1] and an owner-supplied
indeterminate phase. The context-taking setters notify only after a change.
render captures an owning paint snapshot, and accessibility(key, id) supplies
normal Element metadata with ProgressBar role. Determinate metadata contains a
percentage; indeterminate metadata omits a numeric value. The Windows mapping
uses the existing native progress-bar role and keeps the indicator noninteractive.
ProgressView is a ready Render model when an application wants an independent
View rather than a progress member in a larger model.

ColorPickerElement is a ready View model with four retained RGBA Sliders, a live
swatch and an optional hexadecimal label. Its accessibility(base, fallback)
owns metadata for the group, rows, labels, swatch, hexadecimal label and the
existing Slider value actions. Use slider_accessibility_action for numeric
channel changes. The application explicitly notifies after programmatic changes.

The gpui-controls example contains actual View and input calls; the registered
unit sources include normal numeric edit/step/value actions, progress Scene and
AX values, and RGBA slider input and AX value actions. No builds or tests were
executed for this source change.
