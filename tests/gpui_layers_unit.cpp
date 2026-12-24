#include "cx/gpui/layers.hpp"

#include <cassert>
#include <variant>

using namespace cx::gpui;

int main() {
    LayerStack stack;
    Layer base{1, 0, {10, 20, 100, 80}, false, false, true};
    base.commands.emplace_back(DrawRect{{0, 0, 10, 10}, {255, 0, 0}, 0});
    Layer overlay{2, 5, {30, 40, 20, 20}, true, false, false};
    overlay.commands.emplace_back(DrawText{{1, 2}, "top", {0, 0, 0}, 12});
    assert(stack.add(std::move(base)));
    assert(stack.add(std::move(overlay)));
    assert(!stack.add(Layer{1}));

    const auto hit = stack.hit_test({35, 45});
    assert(hit.id == 2 && hit.modal && hit.local_position.x == 5 && hit.local_position.y == 5);
    const auto blocked = stack.hit_test({200, 200});
    assert(blocked.id == 2 && blocked.modal);

    Scene scene;
    assert(stack.flatten(scene));
    assert(scene.complete());
    assert(scene.commands().size() == 4);
    assert(std::holds_alternative<PushClip>(scene.commands()[0]));
    const auto& rect = std::get<DrawRect>(scene.commands()[1]);
    assert(rect.bounds.x == 10 && rect.bounds.y == 20);
    assert(std::holds_alternative<PopClip>(scene.commands()[2]));
    const auto& text = std::get<DrawText>(scene.commands()[3]);
    assert(text.position.x == 31 && text.position.y == 42);

    Layer pass{3, 9, {30, 40, 20, 20}, false, true, false};
    assert(stack.add(std::move(pass)));
    assert(stack.hit_test({35, 45}).id == 2);
    assert(stack.erase(2));
    assert(stack.get(2) == nullptr);
}
