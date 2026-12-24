// SPDX-License-Identifier: Apache-2.0
#include "cx/gpui/color_picker_element.hpp"

#include <cassert>
#include <cstdint>
#include <string>
#include <variant>

using namespace cx::gpui;

// Concrete unit coverage for owned RGBA state, hexadecimal formatting, stable
// IDs, swatch painting, and retained slider input through a real View.
int main() {
    int changes = 0;
    Color last{};
    ColorPickerElement picker(Color{12, 34, 56, 78}, "test-picker", true,
        [&](const Color& value) { ++changes; last = value; });

    assert(picker.color().r == 12 && picker.color().g == 34);
    assert(picker.color().b == 56 && picker.color().a == 78);
    assert(picker.hex_label() == "#0C22384E");
    assert(!picker.set_color(Color{12, 34, 56, 78}));
    assert(picker.set_color(Color{1, 2, 3, 4}));
    assert(changes == 1 && last.r == 1 && last.a == 4);
    assert(picker.hex_label() == "#01020304");

    View<ColorPickerElement> view(std::move(picker));
    Scene scene;
    std::string error;
    assert(view.draw(scene, Rect{0, 0, 360, 220}, error));
    assert(error.empty());
    assert(scene.complete());
    assert(view.tree() != nullptr);
    assert(view.tree()->bounds("test-picker.red"));
    assert(view.tree()->bounds("test-picker.green"));
    assert(view.tree()->bounds("test-picker.blue"));
    assert(view.tree()->bounds("test-picker.alpha"));
    assert(view.tree()->bounds("test-picker.swatch"));

    bool saw_swatch = false;
    for (const auto& command : scene.commands()) {
        if (const auto* rectangle = std::get_if<DrawRect>(&command)) {
            if (rectangle->color.r == 1 && rectangle->color.g == 2 &&
                rectangle->color.b == 3 && rectangle->color.a == 4) saw_swatch = true;
        }
    }
    assert(saw_swatch);

    assert(view.focus("test-picker.red"));
    const auto result = view.dispatch(InputEvent{KeyEvent{Key::right, true, 0, false}});
    assert(result.handled);
    assert(view.needs_frame());
    Scene updated;
    assert(view.draw(updated, Rect{0, 0, 360, 220}, error));
    assert(view.model().color().r == 2);
    assert(view.model().hex_label() == "#02020304");
    assert(view.model().color().g == 2 && view.model().color().b == 3 && view.model().color().a == 4);
    Element root;
    view.update([&](ColorPickerElement& model,Context<ColorPickerElement>& cx) { root=model.render(cx); });
    ElementTree tree(root); tree.arrange({0,0,360,220});
    auto snapshot=build_element_accessibility(root,tree,view.model().accessibility(100));
    const auto* red=snapshot.tree.find(105);
    assert(red && red->role==AccessibilityRole::Slider);
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        tree,snapshot,AccessibilityValueChange{105,"200"},slider_accessibility_action)));
    assert(view.model().color().r==200 && view.model().color().g==2);
    return 0;
}
