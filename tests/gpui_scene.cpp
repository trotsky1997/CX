#include "cx/gpui/scene.hpp"

#include <cassert>
#include <cstdint>
#include <string>
#include <variant>

namespace {

void stores_commands_in_order_and_owns_text() {
    using namespace cx::gpui;

    Scene scene;
    std::string source = "owned label";
    assert(scene.rect(DrawRect{{1, 2, 30, 40}, {0.1f, 0.2f, 0.3f, 1.0f}, 3.0f}));
    assert(scene.push_clip({0, 0, 20, 20}));
    assert(scene.text(DrawText{{4, 5}, source, {1, 1, 1, 1}}));
    assert(scene.image(DrawImage{{6, 7, 8, 9}, 42, 0.5f}));
    assert(scene.pop_clip());
    source.assign("changed");

    const auto commands = scene.commands();
    assert(commands.size() == 5);
    assert(std::holds_alternative<DrawRect>(commands[0]));
    assert(std::holds_alternative<PushClip>(commands[1]));
    assert(std::holds_alternative<DrawText>(commands[2]));
    assert(std::get<DrawText>(commands[2]).text == "owned label");
    assert(std::holds_alternative<DrawImage>(commands[3]));
    assert(std::get<DrawImage>(commands[3]).image == 42);
    assert(std::holds_alternative<PopClip>(commands[4]));
    assert(scene.complete());
}

void enforces_capacity_and_clip_balance() {
    using namespace cx::gpui;

    Scene scene(2);
    assert(scene.complete());
    assert(!scene.pop_clip());
    assert(scene.rect(DrawRect{{0, 0, 1, 1}, {0, 0, 0, 1}}));
    assert(scene.push_clip({0, 0, 1, 1}));
    assert(!scene.text(DrawText{{0, 0}, "full", {1, 1, 1, 1}}));
    assert(!scene.pop_clip());
    assert(!scene.complete());
    assert(scene.commands().size() == 2);

    scene.clear();
    assert(scene.commands().empty());
    assert(scene.complete());
    assert(scene.push_clip({0, 0, 1, 1}));
    assert(scene.pop_clip());
    assert(scene.complete());
}

void zero_capacity_rejects_all_commands() {
    using namespace cx::gpui;

    Scene scene(0);
    assert(!scene.rect(DrawRect{{0, 0, 1, 1}, {0, 0, 0, 1}}));
    assert(!scene.push_clip({0, 0, 1, 1}));
    assert(!scene.pop_clip());
    assert(scene.commands().empty());
    assert(scene.complete());
}

} // namespace

int main() {
    stores_commands_in_order_and_owns_text();
    enforces_capacity_and_clip_balance();
    zero_capacity_rejects_all_commands();
}
