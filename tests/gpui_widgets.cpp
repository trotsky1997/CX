#include "support/cx/gpui/widgets.hpp"

#include <cassert>
#include <string>
#include <vector>

using namespace cx::gpui;

// Scene is supplied by the project. This test scene records emitted commands.
struct RecordingScene : Scene {
    std::vector<DrawRect> rects;
    std::vector<DrawText> texts;
    void rect(DrawRect command) override { rects.push_back(std::move(command)); }
    void text(DrawText command) override { texts.push_back(std::move(command)); }
};

int main() {
    const Color fg{1, 2, 3, 4}, bg{5, 6, 7, 8};
    WidgetStyle style{.foreground=fg, .background=bg, .disabled_foreground=fg,
                      .disabled_background=bg, .hover_background=bg,
                      .focus_color=fg, .font_size=12, .padding=3, .corner_radius=2};
    RecordingScene scene;
    Label label("hello", style);
    label.set_bounds({10, 20, 40, 16});
    label.draw(scene);
    assert(scene.texts.size() == 1 && scene.texts[0].text == "hello");
    assert(scene.texts[0].position.x == 13 && scene.texts[0].position.y == 23);

    int clicks = 0;
    Button button("go", [&] { ++clicks; }, style);
    button.set_bounds({0, 0, 20, 20});
    assert(button.pointer_press({5, 5}));
    assert(!button.pointer_release({25, 5}) && clicks == 0);
    assert(button.pointer_press({5, 5}));
    assert(button.pointer_release({5, 5}) && clicks == 1);
    assert(button.activate() && clicks == 2);
    button.set_enabled(false);
    assert(!button.pointer_press({5, 5}));
    assert(!button.activate() && clicks == 2);
    button.draw(scene);
    assert(scene.rects.size() == 1 && scene.rects[0].bounds.width == 20);

    std::vector<bool> changes;
    Checkbox checkbox("accept", false, [&](bool checked) { changes.push_back(checked); }, style);
    checkbox.set_bounds({0, 0, 30, 20});
    assert(checkbox.pointer_press({2, 2}));
    assert(checkbox.pointer_release({2, 2}) && checkbox.checked());
    assert(changes.size() == 1 && changes[0]);
    assert(checkbox.activate() && !checkbox.checked());
    assert(changes.size() == 2 && !changes[1]);
    checkbox.set_enabled(false);
    assert(!checkbox.activate() && !checkbox.pointer_press({2, 2}));
    assert(changes.size() == 2);
    checkbox.draw(scene);
    assert(scene.texts.back().text == "[ ] accept");
}
