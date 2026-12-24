# Declarative views, elements and local actions

The first declarative CX GPUI stage provides an actual `view build -> layout -> Scene draw` path, persistent model ownership, explicit notification, composable style builders and focused action routing. It uses the existing geometry, layout, entity tree, scene, focus manager and dispatcher. No window, platform renderer, clipboard or backend implementation is replaced by this stage.

This is a self-owned C++ API, with Cpp2 callers using the same C++ interfaces through existing Cpp1 interoperability. The design reference is GPUI's [view/element model](https://gpui.rs/docs/concepts/views-and-elements/) and [action routing model](https://gpui.rs/docs/concepts/actions/). A stateful view rebuilds elements when explicitly notified; layout, paint and input operate on those elements. This implementation does not use a virtual-DOM diff.

## Public entry

Include `cx/gpui/view_context.hpp` (with `support` on the include path). It includes these new header-only components:

| Header | Actual responsibility |
| --- | --- |
| `style.hpp` | Pixel/percentage lengths, chainable layout and paint styles |
| `actions.hpp` | Named/data actions, key strokes, bindings and event propagation |
| `element.hpp` | Value element trees, text/image/custom elements and handlers |
| `element_tree.hpp` | Entity creation, layout, scene painting, focus/hit input and local action routing |
| `view_context.hpp` | Persistent `View<T>`, `Render`/`RenderOnce` concepts, weak listeners and explicit notification |

```cpp
using namespace cx::gpui;

struct Counter {
    int count = 0;
    Element render(Context<Counter>& cx) {
        return div().id("counter").p(12).gap(8)
            .child(text("Count: " + std::to_string(count)))
            .child(div().id("increment").size(120,40)
                .bg(rgb(0x222222)).text_color(rgb(0xffffff))
                .child("Increment")
                .on_click(cx.listener([](Counter& self,
                                        const ClickEvent&,
                                        Context<Counter>& cx) {
                    ++self.count;
                    cx.notify();
                })));
    }
};

View<Counter> view(Counter{});
Scene scene;
std::string error;
bool drawn = view.draw(scene, Rect{0,0,640,480}, error);
```

`draw` builds the tree when dirty, lays it out for the supplied viewport, and appends its commands transactionally to a balanced destination scene. A failed render, capacity limit or failed custom paint leaves the destination unchanged. A successful existing tree remains available after a later render failure. Applications normally clear their frame scene before calling `draw` and then call the existing `Renderer::render`.

`View<T>` owns the model. `View(std::in_place, ...)` constructs nonmovable models directly in their storage. `Render` requires a model method convertible to `Element render(Context<T>&)`. Small value components can implement a `render()` method and be consumed with `render_once(component)` under the `RenderOnce` concept. The persistent state belongs to a view/model, rather than a temporary element.

## Explicit updates and lifetime

`View::update` gives mutable access to the model. An update without `notify` leaves the previous element tree intact. `Context<T>::notify` marks the generation dirty and calls the optional invalidation callback. `View::on_invalidate` should schedule a later UI redraw, for example by calling `Window::request_redraw`; it must not synchronously render the currently active view callback.

Multiple notifications before a frame coalesce into one build. A notification produced during rendering remains pending after that frame. Resize changes layout without invoking the model's render method again. Hover, focus and press states can repaint the existing tree. `needs_frame()` distinguishes these requests from an unchanged view.

`Context<T>::listener` wraps a callback receiving `(T&, const Event&, Context<T>&)`. Its ownership link is weak, so callbacks retained beyond view destruction become inactive. Retained contexts reject state operations after their view expires. Event propagation uses a short-lived weak routing lease; retaining a context does not retain a raw pointer into an old event stack frame.

Models, elements and routes are confined to the UI thread that constructs their view. `Context::post(Dispatcher&, callback)` may enqueue work from a producer; the existing dispatcher must be drained on that UI owner thread. The posted callback receives `(T&, Context<T>&)` and still calls `notify` explicitly. The dispatcher does not create or wake a thread.

## Layout and painting

Containers use vertical flex by default. `.flex_row()` and `.flex_col()` choose a single axis. Builders include:

- `.w(px(...))`, `.h(...)`, percentage lengths and `.size_full()`;
- minimum/maximum size, grow/shrink, padding, margins and gap;
- cross-axis item/self alignment and start/center/end/between/around/evenly main alignment;
- background, text color/size/line height, rectangular border edges and rounded background;
- paint-only hover/focus/pressed/disabled overlays;
- visibility, display omission and enabled state.

The reusable `layout.hpp` now uses the actual `Rect{x,y,width,height}` contract. Its direct unit source was adapted to that contract. Cross-axis minimums above available space are clipped after clamping to their own min/max range, avoiding an inverted clamp interval. Cross-axis stretch honors the item's maximum size.

Text elements reuse `TextLayout` for byte-preserving line boundaries and fallback monospace cell measurement. They emit `DrawText`; image elements emit `DrawImage`. `Element::custom(measure, paint)` lets a component provide actual intrinsic measurement and scene commands. Parent content and viewport clips apply to both painting and hit input.

This stage does not implement flex wrapping, grid, absolute positioning, proportional shaping or a CSS cascade. Text is clipped rather than reflowed to an automatic wrap width. Border edges are rectangular; the background radius is passed to the renderer. There is no claim that these headers provide a new GPU renderer or that every platform draws with hardware acceleration.

## Stable ids, focus and clicks

`.id(...)` names are unique within a built view tree. Click handlers require an explicit id and make the element focusable; `.focusable`/`.tab_stop` control focus eligibility. Duplicate ids and missing click ids fail with the declarative tree position in the error message. Node count and depth limits bound tree creation.

The element tree owns an `EntityTree` for actual bounds and hit input. Pointer events route over the target's ancestry. A left-button down followed by release over the same enabled clickable element generates a click; release outside cancels it. Focused Enter/Space can generate the same click. A notified rebuild restores keyed focus, hover and an in-flight press only while their element still exists and is eligible.

Applications forward normalized `InputEvent` values to `View::dispatch`. `PlatformEventAdapter` supplies those values from the actual Window API. `View::cancel_pointer` clears press/hover on window blur. Raw input handlers support capture and bubble and can stop propagation or prevent the later default focus/key/click behavior.

## Actions and bindings

An action's name is independent of its input source. `Action("editor.save")` creates a name-only action. A typed action carries copyable C++ data:

```cpp
struct Add {
    static constexpr std::string_view action_name = "counter.add";
    int amount = 1;
};

auto value = Action::of(Add{5});
// Element::on_action<Add>(...) receives the Add payload.
// Element::on_action("counter.add", ...) receives the complete Action.
```

Typed handlers require the matching payload type as well as the name. An element's handlers are eligible only on the focused ancestry path. Capture runs from root toward focus and continues by default; bubble runs toward root and consumes by default. A handler calls `propagate()` to continue or `stop_propagation()` to consume. `prevent_default()` suppresses subsequent default input behavior. These operations are available on `EventContext` and the listener's typed `Context<T>`.

`View::dispatch_action` can originate an action from application code. `View::on_action` registers a global fallback that runs only when the focus path leaves the named action unhandled. Menus and command palettes can use this same entry, but this stage does not add a native menu implementation.

`bind_keys` registers `KeyBinding` values such as `{"ctrl-enter", Action::of(Add{1}), "Counter"}`. `.key_context("Counter")` declares a named context on an element. This first version prefers the deepest matching named context, treats a binding without a context as fallback, and lets a later binding at equal depth override an earlier one. If a candidate action has no handler, the next candidate can run. Repeat eligibility is explicit.

Key parsing accepts one keystroke and the keys currently represented by the existing normalized `Key` enum. Unsupported keys and multi-keystroke sequences return explicit errors. Complex context predicates, chord deadlines, expanded platform key inventory and persisted user keymap loading remain later work. `secondary` defaults to Control and can be parsed with an explicit alternative modifier.

## Examples and unit sources

`examples/gpui-declarative/counter.cpp` connects the actual Window/Renderer interfaces to the counter. `counter.cpp2` is an alternate Cpp2 entry invoking the same C++ implementation. Their shared application loop forwards input and resize/redraw events, and reports failures returned by the platform or declarative draw path.

The new independent unit sources are:

- `tests/gpui_declarative_style.cpp`: flex distribution, percentages, min/max, hidden/display behavior, text inheritance, custom paint, transaction failure and declaration errors;
- `tests/gpui_declarative_actions.cpp`: typed payloads, capture/bubble order, focus isolation, context precedence/fallback, repeat policy, default prevention, pointer cancellation and supported keystrokes;
- `tests/gpui_declarative_view.cpp`: explicit notification, cached paint states, action-to-model updates, keyed press/focus restoration, notifications during render, failed frames, weak lifetime and queued UI work.

These files have been written and handed to root build registration. No compilation, application execution, test execution, hash checking, baseline work or cross-review was performed for this stage.
