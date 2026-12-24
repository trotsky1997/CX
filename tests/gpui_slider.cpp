// SPDX-License-Identifier: Apache-2.0
#include "cx/gpui/slider.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace cx::gpui;
void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
bool same(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }
Point center(Rect rect) { return {rect.x + rect.width / 2, rect.y + rect.height / 2}; }
KeyEvent key(Key value, std::uint8_t modifiers = 0) { return {value, true, modifiers, false}; }
PointerEvent pointer(PointerEvent::Kind kind, Point point, MouseButton button = MouseButton::none) { return {kind, point, button}; }
template<class Action> void invalid(Action action) {
    try { action(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("expected an invalid slider configuration");
}
struct Model {
    Slider slider{{0, 100, 5}, 25};
    int changes = 0;
    double last = 25;
    bool show = true, enabled = true;
    Element render(Context<Model>& context) {
        auto root = div(); root.id("window").size_full().flex_col().items_start().enabled(enabled);
        if (show) root.child(slider.render(context, "volume", [](Model& model, double value) { ++model.changes; model.last = value; }));
        return root;
    }
};
Scene frame(View<Model>& view) {
    Scene scene; std::string error;
    expect(view.draw(scene, {10, 20, 240, 100}, error), error.c_str());
    expect(scene.complete(), "slider custom paint preserves balanced scene clips"); return scene;
}
void bounded_values_and_actual_scene() {
    SliderState value({0, 10, 3}, 4);
    expect(value.value() == 3, "step snapping is anchored to the declared minimum");
    expect(value.set_value(1000) && value.value() == 10, "out-of-range programmatic values clamp to the true maximum endpoint");
    (void)value.handle(key(Key::left)); expect(value.value() == 9, "a non-grid maximum steps back to its previous real grid value");
    (void)value.handle(key(Key::right)); expect(value.value() == 10, "the last partial step reaches the maximum endpoint");
    (void)value.handle(key(Key::home)); expect(value.value() == 0, "Home selects the actual minimum");
    SliderState fixed({7, 7, 1}, -100); (void)fixed.handle(key(Key::end));
    expect(fixed.value() == 7, "a zero-width range remains bounded without division by zero");
    SliderState fraction({-1, 1, 0.1}, 0.3); (void)fraction.handle(key(Key::left));
    expect(std::abs(fraction.value() - 0.2) < 1e-12, "fractional arrow steps do not skip a tick through rounding error");
    invalid([&] { value.set_range({10, 0, 1}); });
    invalid([&] { value.set_range({0, 10, 0}); });
    invalid([&] { value.set_value(std::numeric_limits<double>::quiet_NaN()); });
    invalid([&] { SliderState bad({0, std::numeric_limits<double>::infinity(), 1}); });
    expect(value.range().maximum == 10 && value.value() == 0, "rejected range/value changes do not mutate existing state");
    View<Model> view(std::in_place); const auto scene = frame(view);
    int track = 0, fill = 0, thumb = 0;
    const auto style = view.model().slider.state()->style();
    for (const auto& command : scene.commands()) if (const auto* rect = std::get_if<DrawRect>(&command)) {
        if (same(rect->color, style.track)) ++track;
        if (same(rect->color, style.fill)) ++fill;
        if (same(rect->color, style.thumb)) ++thumb;
    }
    expect(track == 1 && fill == 1 && thumb == 1, "the real ElementTree Scene contains a track, filled interval and thumb");
    const auto geometry = view.model().slider.state()->geometry();
    expect(geometry.track.width > 0 && std::abs(geometry.fill.width / geometry.track.width - 0.25f) < 1e-5f &&
        geometry.thumb.width == style.thumb_diameter, "painted geometry represents the actual bounded value");
}
void real_focus_keyboard_and_invalidation() {
    View<Model> view(std::in_place); (void)frame(view);
    expect(view.focus("volume"), "slider participates in the existing focus manager");
    const auto storage = view.model().slider.state(); const auto before = view.render_count();
    expect(view.dispatch(key(Key::right)).handled && view.model().slider.value() == 30 && view.model().changes == 1 && view.model().last == 30,
        "focused ArrowRight changes the actual shared state and calls its model listener");
    expect(view.needs_frame(), "a changed slider schedules a real View repaint/rebuild");
    (void)frame(view);
    expect(view.render_count() > before && view.model().slider.state() == storage && view.tree()->focused_id() == "volume",
        "state ownership and stable focus survive the actual ElementTree rebuild");
    (void)view.dispatch(key(Key::end)); expect(view.model().slider.value() == 100, "End reaches maximum through normal input routing");
    const auto changes = view.model().changes;
    (void)view.dispatch(key(Key::up)); expect(view.model().changes == changes, "unchanged endpoint does not emit another change callback");
    (void)view.dispatch(key(Key::home)); expect(view.model().slider.value() == 0, "Home reaches minimum through normal input routing");
    (void)view.dispatch(key(Key::right, static_cast<std::uint8_t>(Modifier::control)));
    expect(view.model().slider.value() == 0, "modified shortcuts remain available to the surrounding application");
    view.update([](Model& model, Context<Model>& context) { model.slider.set_enabled(false); context.notify(); });
    (void)frame(view); expect(!view.focus("volume"), "disabled slider is removed from enabled focus traversal");
    (void)view.dispatch(key(Key::right)); expect(view.model().slider.value() == 0, "disabled control does not consume a value mutation");
}
void drag_capture_rebuild_and_cancel() {
    View<Model> view(std::in_place); (void)frame(view);
    auto geometry = view.model().slider.state()->geometry();
    auto grab = center(geometry.thumb); grab.x += 3;
    expect(view.dispatch(pointer(PointerEvent::Kind::down, grab, MouseButton::left)).handled,
        "pointer press reaches the real slider element");
    expect(view.model().slider.value() == 25 && view.model().slider.state()->dragging() && view.tree()->interaction().pressed == "volume",
        "thumb grab retains its offset and captures without jumping the value");
    (void)view.dispatch(pointer(PointerEvent::Kind::move, {geometry.track.x + geometry.track.width + 100, -100}));
    expect(view.model().slider.value() == 100, "captured motion outside the control routes to the owner and clamps its value");
    (void)frame(view);
    expect(view.tree()->interaction().pressed == "volume" && view.model().slider.state()->dragging(),
        "a value-triggered rebuild restores the same explicit pointer capture");
    (void)view.dispatch(pointer(PointerEvent::Kind::leave, {-200, -200}));
    (void)view.dispatch(pointer(PointerEvent::Kind::move, {-200, -200}));
    expect(view.model().slider.value() == 0, "pointer leave does not destroy an active captured drag");
    (void)view.dispatch(pointer(PointerEvent::Kind::up, {-200, -200}, MouseButton::left));
    expect(!view.model().slider.state()->dragging() && view.tree()->interaction().pressed.empty(), "release outside ends both capture and shared drag state");
    (void)frame(view); geometry = view.model().slider.state()->geometry();
    (void)view.dispatch(pointer(PointerEvent::Kind::down, center(geometry.thumb), MouseButton::left));
    view.cancel_pointer();
    expect(!view.model().slider.state()->dragging(), "window/pointer cancellation reaches the captured control");
    (void)view.dispatch(pointer(PointerEvent::Kind::move, center(geometry.track)));
    expect(view.model().slider.value() == 0, "hover after cancellation cannot continue a ghost drag");
    (void)view.dispatch(pointer(PointerEvent::Kind::down, center(geometry.thumb), MouseButton::left));
    view.update([](Model& model, Context<Model>& context) { model.show = false; context.notify(); });
    (void)frame(view); expect(!view.model().slider.state()->dragging(), "removing a captured element cancels its retained shared drag state");
    view.update([](Model& model, Context<Model>& context) { model.show = true; context.notify(); });
    (void)frame(view); geometry = view.model().slider.state()->geometry();
    (void)view.dispatch(pointer(PointerEvent::Kind::down, center(geometry.thumb), MouseButton::left));
    view.update([](Model& model, Context<Model>& context) { model.enabled = false; context.notify(); });
    (void)frame(view); expect(!view.model().slider.state()->dragging(), "ancestor disable also cancels the previous capture owner before reuse");
}
void explicit_capture_preserves_click_behavior() {
    int events = 0, cancels = 0, clicks = 0;
    auto root = div(); root.id("root").flex_col().items_start();
    root.child(div().id("drag").size(50, 20).pointer_capture().on_input([&](const InputEvent& event, EventContext&) {
        if (const auto* value = std::get_if<PointerEvent>(&event)) { ++events; if (value->kind == PointerEvent::Kind::cancel) ++cancels; }
    }));
    root.child(div().id("button").size(50, 20).on_click([&](const ClickEvent&, EventContext&) { ++clicks; }));
    ElementTree tree(std::move(root)); tree.arrange({0, 0, 100, 100});
    (void)tree.dispatch(pointer(PointerEvent::Kind::down, {5, 5}, MouseButton::left));
    expect(tree.focused_id().empty() && tree.interaction().pressed == "drag", "explicit capture does not itself create a tab stop or click activation");
    (void)tree.dispatch(pointer(PointerEvent::Kind::move, {500, 500})); tree.cancel_pointer();
    expect(events == 3 && cancels == 1 && clicks == 0, "capture-only input receives outside movement and its real cancel event");
    (void)tree.dispatch(pointer(PointerEvent::Kind::down, {5, 25}, MouseButton::left));
    (void)tree.dispatch(pointer(PointerEvent::Kind::up, {5, 25}, MouseButton::left));
    expect(clicks == 1, "ordinary existing on_click press/release still activates once");
    (void)tree.dispatch(pointer(PointerEvent::Kind::down, {5, 25}, MouseButton::left));
    (void)tree.dispatch(pointer(PointerEvent::Kind::up, {500, 500}, MouseButton::left));
    expect(clicks == 1, "ordinary outside release retains its previous non-click semantics");
    invalid([] { ElementTree bad(div().pointer_capture()); });
}
void actual_accessibility_value_action() {
    View<Model> owner(std::in_place); auto context = owner.context();
    auto root = div(); root.id("window").child(owner.model().slider.render(context, "volume", [](Model& model, double value) { ++model.changes; model.last = value; }));
    ElementTree elements(root); elements.arrange({0, 0, 240, 100});
    Scene scene; std::string error; expect(elements.paint(scene, error), error.c_str());
    auto lookup = [&](const Element& element) -> std::optional<ElementAccessibilityMetadata> {
        if (element.id() == "volume") return owner.model().slider.accessibility(2, "Volume");
        ElementAccessibilityMetadata window; window.id = 1; return window;
    };
    auto snapshot = build_element_accessibility(root, elements, lookup);
    expect(snapshot.tree.find(2)->role == AccessibilityRole::Slider && snapshot.tree.find(2)->value == "25",
        "the existing accessibility snapshot exposes a real slider role and current value");
    auto result = dispatch_element_accessibility_action(elements, snapshot, AccessibilityValueChange{2, "43"}, slider_accessibility_action);
    expect(std::holds_alternative<std::monostate>(result) && owner.model().slider.value() == 45 && owner.model().last == 45 && owner.model().changes == 1,
        "accessibility value change follows the actual typed action, snapping and model listener path");
    snapshot = build_element_accessibility(root, elements, lookup);
    expect(snapshot.tree.find(2)->value == "45" && snapshot.tree.find(2)->focused, "rebuilt metadata reflects the changed value and actual focus");
    result = dispatch_element_accessibility_action(elements, snapshot, AccessibilityValueChange{2, "nan"}, slider_accessibility_action);
    expect(std::holds_alternative<AccessibilityActionError>(result) && owner.model().slider.value() == 45, "nonfinite accessibility input cannot mutate a slider");
}
}
int main() {
    try {
        bounded_values_and_actual_scene(); real_focus_keyboard_and_invalidation(); drag_capture_rebuild_and_cancel();
        explicit_capture_preserves_click_behavior(); actual_accessibility_value_action();
        std::cout << "GPUI declarative slider units\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
