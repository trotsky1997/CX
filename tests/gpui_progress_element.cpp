#include "cx/gpui/progress_element.hpp"
#include "cx/gpui/view_context.hpp"
#include "cx/gpui/accessibility_win.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <variant>

namespace {
using namespace cx::gpui;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "Progress test failed: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool near(float a, float b) { return std::abs(a - b) < 0.001f; }

template<class F> void rejects(F operation) {
    bool caught = false;
    try { operation(); }
    catch (const std::invalid_argument&) { caught = true; }
    check(caught, "invalid argument rejected");
}

const DrawRect& rectangle(const Scene& scene, std::size_t index) {
    check(index < scene.commands().size(), "rectangle index");
    const auto* rect = std::get_if<DrawRect>(&scene.commands()[index]);
    check(rect != nullptr, "rectangle command");
    return *rect;
}

void test_state() {
    ProgressElement progress("Download", 0.25f);
    auto access = progress.accessibility();
    check(access.label == "Download" && access.mode == ProgressMode::determinate &&
          access.value && near(*access.value, 0.25f), "determinate accessibility");
    check(!progress.set_value(0.25f), "unchanged value");
    check(progress.set_value(2) && near(progress.value(), 1), "upper clamp");
    check(progress.set_value(-2) && near(progress.value(), 0), "lower clamp");
    check(progress.set_indeterminate(0.5f), "enter indeterminate");
    access = progress.accessibility();
    check(access.mode == ProgressMode::indeterminate && !access.value, "unknown value");
    check(!progress.set_indeterminate(0.5f), "unchanged phase");
    check(progress.set_indeterminate(5) && near(progress.phase(), 1), "phase clamp");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    rejects([&] { progress.set_value(nan); });
    rejects([&] { progress.set_indeterminate(inf); });
    check(progress.mode() == ProgressMode::indeterminate && near(progress.phase(), 1),
          "invalid update preserves state");
    check(progress.set_value(0) && progress.mode() == ProgressMode::determinate,
          "return to determinate");
    check(progress.set_label("Complete") && !progress.set_label("Complete"), "label changes");
    check(progress.accessibility().label == "Complete", "updated accessible label");
    ProgressStyle invalid;
    invalid.bar_height = -1;
    rejects([&] { ProgressElement bad("", 0, invalid); });
    rejects([&] { ProgressElement bad("", inf); });
}

void test_layout_and_paint() {
    ProgressElement progress("Loading", 0.25f);
    const auto size = progress.measure({100, 80});
    check(near(size.width, 100) && near(size.height, 24), "preferred size");
    check(near(progress.measure({-1, 3}).width, 0) &&
          near(progress.measure({-1, 3}).height, 3), "constrained size");
    Scene scene(8);
    check(progress.paint(scene, {10, 20, 100, 24}), "paint determinate");
    check(scene.commands().size() == 3, "label track and fill");
    const auto* text = std::get_if<DrawText>(&scene.commands()[0]);
    check(text && text->text == "Loading" && near(text->position.x, 10), "label command");
    check(near(rectangle(scene, 1).bounds.y, 38) &&
          near(rectangle(scene, 1).bounds.width, 100), "track bounds");
    check(near(rectangle(scene, 2).bounds.width, 25), "fill bounds");
    scene.clear();
    progress.set_value(0);
    check(progress.paint(scene, {0, 0, 100, 6}) && scene.commands().size() == 1,
          "zero progress and short layout");
    scene.clear();
    progress.set_indeterminate(0);
    check(progress.paint(scene, {0, 0, 100, 6}), "initial phase paint");
    check(near(rectangle(scene, 1).bounds.x, 0) &&
          near(rectangle(scene, 1).bounds.width, 30), "initial segment");
    scene.clear();
    progress.set_indeterminate(1);
    check(progress.paint(scene, {0, 0, 100, 6}), "final phase paint");
    check(near(rectangle(scene, 1).bounds.x, 70), "final segment bounds");
    scene.clear();
    check(progress.paint(scene, {0, 0, 0, 6}) && scene.commands().empty(), "empty bounds");
    Scene limited(1);
    check(!progress.paint(limited, {0, 0, 100, 6}), "scene capacity failure");
}

struct Owner {
    ProgressElement progress{"Transfer", 0.5f};
    Element render(Context<Owner>&) {
        auto element = progress.render();
        element.id("progress").size_full();
        return element;
    }
};

void test_view_updates() {
    View<Owner> view(Owner{});
    Scene scene(32);
    std::string error;
    const Rect viewport{0, 0, 100, 24};
    check(view.draw(scene, viewport, error), "initial view draw");
    check(!view.needs_frame(), "initial frame acknowledged");
    const auto count = view.render_count();
    view.update([](Owner& owner, Context<Owner>& context) {
        check(!owner.progress.set_value(0.5f, context), "unchanged owner value");
    });
    check(!view.needs_frame(), "no invalidation for unchanged state");
    view.update([](Owner& owner, Context<Owner>& context) {
        owner.progress.set_indeterminate(0.75f, context);
        owner.progress.set_label("Waiting", context);
    });
    check(view.needs_frame(), "owner invalidates view");
    scene.clear();
    check(view.draw(scene, viewport, error), "updated view draw");
    check(view.render_count() == count + 1, "one rebuild for changes");
    check(view.model().progress.accessibility().label == "Waiting" &&
          !view.model().progress.accessibility().value, "owner accessibility");
    bool found_label = false;
    for (const auto& command : scene.commands()) {
        if (const auto* text = std::get_if<DrawText>(&command))
            found_label = found_label || text->text == "Waiting";
    }
    check(found_label, "updated label painted");
    view.update([](Owner& owner, Context<Owner>& context) {
        owner.progress.set_value(1, context);
    });
    scene.clear();
    check(view.draw(scene, viewport, error), "completion draw");
    check(view.model().progress.accessibility().value == 1.0f, "completion value");
    auto root=div().id("progress-owner").size_full().child(view.model().progress.render().id("value"));
    ElementTree elements(root); elements.arrange({0,0,100,24});
    const auto progress_lookup=view.model().progress.accessibility("value",501);
    auto snapshot=build_element_accessibility(root,elements,[progress_lookup](const Element& element)
        ->std::optional<ElementAccessibilityMetadata> {
        if(element.id()=="progress-owner") {
            ElementAccessibilityMetadata owner; owner.id=500; owner.role=AccessibilityRole::Group;
            return owner;
        }
        return progress_lookup(element);
    });
    const auto* value=snapshot.tree.find(501);
    check(value && value->role==AccessibilityRole::ProgressBar && value->value=="100.000000%",
          "normal element accessibility progress value");
    check(msaa_role(AccessibilityRole::ProgressBar)==0x30,"native progress role");
    check((msaa_state(*value)&0x00100000)==0,"progress is not interactive");
    View<ProgressView> ready(ProgressView("ready",ProgressElement("Task",0.1f)));
    scene.clear(); check(ready.draw(scene,{0,0,100,24},error),"ready progress view");
    ready.update([](ProgressView& model,Context<ProgressView>& cx) {
        model.progress().set_value(0.6f,cx);
    });
    check(ready.needs_frame(),"ready view explicit notification");
}
} // namespace

int main() {
    test_state();
    test_layout_and_paint();
    test_view_updates();
    return EXIT_SUCCESS;
}
