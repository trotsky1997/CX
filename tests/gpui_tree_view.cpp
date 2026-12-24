#include "../support/cx/gpui/tree_view.hpp"

#include <cassert>
#include <variant>

using namespace cx::gpui;

int main() {
    TreeModel model;
    assert(model.add(1, 0, "root"));
    assert(model.add(2, 1, "alpha"));
    assert(model.add(3, 2, "leaf"));
    assert(model.add(4, 1, "beta"));

    TreeView view(model);
    view.set_bounds({10, 20, 180, 48});
    auto items = view.accessibility_snapshot();
    assert(items.size() == 4);
    assert(items[0].id == 1 && items[0].depth == 0 && items[0].has_children && items[0].expanded);
    assert(items[2].id == 3 && items[2].depth == 2 && items[2].visible);

    // Twisties toggle expansion, while label clicks select.
    assert(view.pointer_down({12, 22}));
    assert(!model.visible_rows()[0].expanded);
    assert(model.visible_rows().size() == 1);
    assert(view.pointer_down({40, 22}));
    assert(model.selection() == 1);
    assert(view.pointer_down({12, 22}));
    assert(model.visible_rows().size() == 4);

    // Keyboard navigation expands, selects descendants, and scrolls selection into view.
    assert(view.key_down(Key::down));
    assert(model.selection() == 2);
    assert(view.key_down(Key::right));
    assert(model.selection() == 3);
    assert(view.key_down(Key::end));
    assert(model.selection() == 4);
    assert(view.key_down(Key::up));
    assert(model.selection() == 3);
    assert(view.key_down(Key::left));
    assert(model.selection() == 2);
    assert(view.scroll_offset() > 0.0F);
    items = view.accessibility_snapshot();
    assert(items[1].selected && items[1].focused);

    Scene scene;
    assert(view.render(scene));
    assert(scene.complete());
    bool saw_clip = false;
    bool saw_text = false;
    for (const auto& command : scene.commands()) {
        saw_clip = saw_clip || std::holds_alternative<PushClip>(command);
        saw_text = saw_text || std::holds_alternative<DrawText>(command);
    }
    assert(saw_clip && saw_text);
}
