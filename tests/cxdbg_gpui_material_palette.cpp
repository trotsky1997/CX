// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_gpui_material_view.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx;
using namespace cx::gpui;
using namespace cx::debug;
using namespace cx::debug::gpui_material_view;
void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
DebugMaterials fixture(std::size_t count = 20) {
    DebugMaterials data; data.status = "parsed"; data.format = "unit-input"; data.address_kind = "rva";
    for (std::size_t index = 0; index < count; ++index)
        data.lines.push_back({index * 16, 8, index % 2 ? "recorded/beta.cpp" : "recorded/alpha.cpp", "unit",
                              static_cast<std::uint32_t>(index + 1), {}});
    return data;
}
const PaletteCommand& command(const std::vector<PaletteCommand>& commands, const std::string& id) {
    const auto found = std::find_if(commands.begin(), commands.end(), [&](const auto& item) { return item.id == id; });
    if (found == commands.end()) throw std::runtime_error("missing actual material command"); return *found;
}
void actual_material_actions_and_availability() {
    Model model(fixture());
    const auto initial = material_commands(model);
    expect(command(initial, "next-page").enabled && !command(initial, "previous-page").enabled && !command(initial, "clear-filter").enabled,
        "command availability derives from the actual loaded model rather than a second invented material state");
    expect(apply_material_action(model, Action::of(ScrollRows{8})) && model.first_visible() == 8, "page action uses the existing bounded Model scroll operation");
    expect(apply_material_action(model, Action::of(SelectVisibleRow{0})) && model.selected_index() == 8, "selection action uses the actual page-relative row selection");
    expect(apply_material_action(model, Action::of(FilterRecordedSource{"recorded/beta.cpp"})) && model.visible_count() == 10 && model.first_visible() == 0,
        "source command uses recorded path data in the existing filter without opening a path");
    const auto filtered = material_commands(model);
    expect(command(filtered, "clear-filter").enabled && command(filtered, "filter-source/2").action.get<FilterRecordedSource>()->source == "recorded/beta.cpp",
        "the real Action retains its supplied source payload and current filter availability");
    expect(apply_material_action(model, Action::of(ClearFilter{})) && model.filter().empty() && model.visible_count() == 20,
        "clear action restores the existing material row set");
    const auto previous = model.first_visible();
    expect(!apply_material_action(model, Action::named(std::string(ScrollRows::action_name), ClearFilter{})) && model.first_visible() == previous,
        "an action name with a wrong typed payload cannot mutate the read-only viewer state");
    expect(!apply_material_action(model, Action("debug.attach")), "unrelated debugging operations have no dispatch path in the material viewer");
    auto many = fixture(140); for (std::size_t index = 0; index < many.lines.size(); ++index) many.lines[index].source = "recorded/unit-" + std::to_string(index) + ".cpp";
    Model large(many); expect(material_commands(large).size() == 128 && large.rows().size() == 140,
        "palette source commands are bounded while the existing material dataset remains intact");
}
void connect(View<Viewer>& view, Dispatcher& dispatcher) {
    view.update([&](Viewer& model) {
        model.set_dispatch([&](const Action& action) { return dispatcher.post([&view, action] { (void)view.dispatch_action(action); }); });
    });
    view.bind_keys(material_key_bindings());
}
Scene frame(View<Viewer>& view) {
    Scene scene; std::string error;
    expect(view.draw(scene, {0, 0, 900, 520}, error), error.c_str());
    expect(scene.complete(), "actual viewer and composed palette preserve balanced Scene painting"); return scene;
}
KeyEvent key(Key value, std::uint8_t modifiers = 0) { return {value, true, modifiers, false}; }
void open(View<Viewer>& view) {
    expect(view.dispatch(key(Key::enter, static_cast<std::uint8_t>(Modifier::control))).handled,
        "existing viewer key bindings dispatch the real ToggleCommands action");
    (void)frame(view);
    expect(view.model().palette().is_open() && view.tree()->focused_id() == "material-commands/query", "viewer palette opens with actual query focus");
}
void choose(View<Viewer>& view, const std::string& query) {
    (void)view.dispatch(TextEvent{query}); (void)frame(view);
    expect(view.model().palette().state()->size() == 1, "viewer query narrows to the requested actual application command");
    (void)view.dispatch(key(Key::enter));
}
void palette_drives_the_real_viewer_actions() {
    Dispatcher dispatcher(32); View<Viewer> view(std::in_place, fixture()); connect(view, dispatcher); (void)frame(view);
    expect(view.focus("materials"), "the original material surface is focusable for legacy text filtering");
    const auto shared = view.model().palette().state();
    open(view); choose(view, "next");
    expect(view.model().materials().first_visible() == 0 && dispatcher.pending() == 1, "palette acceptance queues a real Action before model execution");
    (void)dispatcher.run_pending(32); expect(view.model().materials().first_visible() == 8, "the actual viewer action handler pages the existing material model");
    (void)frame(view); expect(view.tree()->focused_id() == "materials" && view.model().palette().state() == shared,
        "closing restores material focus and retains the same command state across rebuilds");
    open(view); choose(view, "select"); (void)dispatcher.run_pending(32); (void)frame(view);
    expect(view.model().materials().selected_index() == 8, "the selected command updates the existing physical row selection");
    open(view); choose(view, "beta"); (void)dispatcher.run_pending(32); (void)frame(view);
    expect(view.model().materials().filter() == "recorded/beta.cpp" && view.model().materials().visible_count() == 10,
        "a command carrying the recorded path filters actual loaded rows");
    open(view); choose(view, "clear-filter"); (void)dispatcher.run_pending(32); (void)frame(view);
    expect(view.model().materials().filter().empty() && view.model().materials().visible_count() == 20, "clear-filter command restores actual model content");
}
void original_inputs_and_context_shortcuts_remain_live() {
    Dispatcher dispatcher(32); View<Viewer> view(std::in_place, fixture()); connect(view, dispatcher); (void)frame(view); (void)view.focus("materials");
    (void)view.dispatch(TextEvent{"beta"});
    expect(view.model().materials().filter() == "beta" && view.model().materials().visible_count() == 10,
        "ordinary material-surface typing retains the original filter behavior");
    (void)view.dispatch(key(Key::backspace)); expect(view.model().materials().filter() == "bet", "legacy Backspace still edits the material filter");
    (void)view.dispatch(key(Key::escape)); expect(view.model().materials().filter().empty(), "Escape outside the palette retains the original clear operation");
    (void)frame(view);
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::wheel, {100, 180}, MouseButton::none, 0, -1});
    expect(view.model().materials().first_visible() == 3, "legacy wheel input scrolls the same real rows");
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down, {60, 184}, MouseButton::left});
    expect(view.model().materials().selected_index() == 5, "legacy row click uses actual surface-relative row geometry");
    (void)view.dispatch(key(Key::down, static_cast<std::uint8_t>(Modifier::alt)));
    expect(view.model().materials().first_visible() == 11, "context-scoped Alt+Down uses the same actual page Action");
    (void)view.dispatch(key(Key::up, static_cast<std::uint8_t>(Modifier::alt)));
    expect(view.model().materials().first_visible() == 3, "context-scoped Alt+Up retains bounded navigation");
    (void)view.dispatch_action(Action::of(FilterRecordedSource{"recorded/alpha.cpp"})); (void)frame(view);
    open(view); (void)view.dispatch(key(Key::escape)); (void)frame(view);
    expect(view.model().materials().filter() == "recorded/alpha.cpp" && view.tree()->focused_id() == "materials",
        "Escape closes an open palette and returns focus without clearing the underlying material search");
}
void translated_material_paint_has_real_capacity_result() {
    Model model(fixture()); Scene scene;
    expect(model.paint(scene, {50, 70, 900, 520}, true), "the actual material paint path accepts an Element content rectangle");
    const auto* background = std::get_if<DrawRect>(&scene.commands()[0]);
    expect(background && background->bounds.x == 50 && background->bounds.y == 70, "material drawing uses its actual composed surface origin");
    Scene limited(1); expect(!model.paint(limited, {0, 0, 900, 520}), "Scene exhaustion is reported to the real custom-element painter");
}
}
int main() {
    try {
        actual_material_actions_and_availability(); palette_drives_the_real_viewer_actions();
        original_inputs_and_context_shortcuts_remain_live(); translated_material_paint_has_real_capacity_result();
        std::cout << "CXDBG GPUI material palette units\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
