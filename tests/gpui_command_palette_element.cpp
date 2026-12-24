// SPDX-License-Identifier: Apache-2.0
#include "cx/gpui/command_palette_element.hpp"
#include <iostream>
#include <map>
#include <stdexcept>

namespace {
using namespace cx::gpui;
void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
struct Add { static constexpr std::string_view action_name = "palette-test.add"; int amount; };
struct Reset { static constexpr std::string_view action_name = "palette-test.reset"; };
struct Open { static constexpr std::string_view action_name = "palette-test.open"; };
std::vector<PaletteCommand> commands() {
    return {{"add", "Add Forty Two", Action::of(Add{42}), {}, "counter"},
            {"off", "Unavailable", Action::of(Add{999}), {}, "counter", false},
            {"reset", "Reset Counter", Action::of(Reset{}), "Ctrl+Backspace", "counter"},
            {"lower", "Subtract One", Action::of(Add{-1}), {}, "counter"}};
}
struct Model {
    CommandPaletteElement palette{41, commands()};
    int value = 7;
    Element render(Context<Model>& context) {
        auto root = div(); root.id("window").size_full().flex_col().items_start().gap(8)
            .on_action<Add>(context.listener([](Model& model, const Add& action, Context<Model>& ctx) { model.value += action.amount; ctx.notify(); }))
            .on_action<Reset>(context.listener([](Model& model, const Reset&, Context<Model>& ctx) { model.value = 0; ctx.notify(); }))
            .on_action<Open>(context.listener([](Model& model, const Open&, Context<Model>& ctx) { model.palette.open(ctx, "palette", "open"); }));
        root.child(div().id("open").size(180, 32).on_click(context.listener([](Model& model, const ClickEvent&, Context<Model>& ctx) {
            model.palette.open(ctx, "palette", "open");
        })).child(text("Commands").id("open/title")));
        root.child(palette.render(context, "palette"));
        root.capture_input(context.listener([](Model& model,const InputEvent& event,Context<Model>& ctx) {
            (void)model.palette.observe_outside(ctx,event);
        }));
        return root;
    }
};
void connect(View<Model>& view, Dispatcher& dispatcher) {
    view.update([&](Model& model) {
        model.palette.set_dispatch([&view, &dispatcher](const Action& action) {
            return dispatcher.post([&view, action] { (void)view.dispatch_action(action); });
        });
    });
}
Scene frame(View<Model>& view) {
    Scene scene; std::string error;
    expect(view.draw(scene, {0, 0, 520, 420}, error), error.c_str());
    expect(scene.complete(), "palette/text-field paint preserves balanced real Scene clips"); return scene;
}
void open(View<Model>& view) {
    view.update([](Model& model, Context<Model>& context) { model.palette.open(context, "palette", "open"); });
    (void)frame(view);
    expect(view.tree()->focused_id() == "palette/query", "opening requests actual focus on the query element");
}
KeyEvent key(Key value, std::uint8_t modifiers = 0) { return {value, true, modifiers, false}; }
Point center(Rect rect) { return {rect.x + rect.width / 2, rect.y + rect.height / 2}; }
void filtering_keyboard_actual_action_and_shared_state() {
    Dispatcher dispatcher(16); View<Model> view(std::in_place); connect(view, dispatcher); (void)frame(view);
    expect(!view.tree()->bounds("palette/query"), "closed palette has no active query or result elements");
    view.bind_keys({{"ctrl-enter", Action::of(Open{})}});
    expect(view.focus("open"), "ordinary application focus exists before the palette opens");
    expect(view.dispatch(key(Key::enter, static_cast<std::uint8_t>(Modifier::control))).handled,
        "the actual existing KeyBinding dispatch can open the composed palette");
    auto scene = frame(view);
    bool query = false, title = false, shortcut = false;
    for (const auto& command : scene.commands()) if (const auto* text = std::get_if<DrawText>(&command)) {
        query |= text->text.empty(); title |= text->text == "Add Forty Two"; shortcut |= text->text == "Ctrl+Backspace";
    }
    expect(query && title && shortcut, "real TextField and result labels are present in the Scene");
    const auto shared = view.model().palette.state();
    expect(view.dispatch(TextEvent{"reset"}).handled && shared->query() == "reset" && shared->size() == 1 && shared->visible_at(0)->id == "reset",
        "actual unsaved TextEvent edits the query and filters the supplied command model");
    (void)frame(view); expect(view.model().palette.state() == shared && view.tree()->focused_id() == "palette/query",
        "query, selected command and owned TextField survive real View rebuilds");
    (void)view.dispatch(key(Key::a, static_cast<std::uint8_t>(Modifier::control)));
    (void)view.dispatch(TextEvent{"add"});
    expect(shared->query() == "add" && shared->visible_at(0)->id == "add", "TextField selection/replacement feeds the same actual filter");
    (void)view.dispatch(key(Key::enter));
    expect(!shared->is_open() && view.model().value == 7 && dispatcher.pending() == 1,
        "Enter injects the real typed Action into the explicit dispatcher and closes on acceptance");
    expect(dispatcher.run_pending(16) == 1 && view.model().value == 49,
        "after the input guard returns, existing View::dispatch_action handles the preserved Add{42} payload");
    (void)frame(view); expect(view.tree()->focused_id() == "open", "successful dispatch restores the requested application focus");
    open(view); (void)view.dispatch(key(Key::down));
    expect(shared->selection() == 2 && shared->visible_at(*shared->selection())->id == "reset", "Down skips a disabled command");
    (void)view.dispatch(key(Key::up)); expect(shared->selection() == 0, "Up navigates back through enabled commands");
    (void)view.dispatch(key(Key::escape)); (void)frame(view);
    expect(!shared->is_open() && dispatcher.pending() == 0 && view.tree()->focused_id() == "open", "Escape dismisses without executing any command");
}
void mouse_execution_and_stale_row_gesture() {
    Dispatcher dispatcher(16); View<Model> view(std::in_place); connect(view, dispatcher); open(view);
    const auto row_id = view.model().palette.row_id("palette", "add");
    const auto bounds = view.tree()->bounds(row_id); expect(bounds.has_value(), "rendered command row has actual layout bounds");
    const auto point = center(*bounds);
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down, point, MouseButton::left});
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::up, point, MouseButton::left});
    expect(dispatcher.pending() == 1 && !view.model().palette.is_open(), "mouse row click invokes the same Action dispatcher");
    (void)dispatcher.run_pending(16); expect(view.model().value == 49, "mouse dispatch reaches actual application action handling");
    open(view);
    const auto original = center(*view.tree()->bounds(view.model().palette.row_id("palette", "add")));
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down, original, MouseButton::left});
    view.update([](Model& model, Context<Model>& context) { (void)model.palette.state()->set_query("reset"); context.notify(); });
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::up, original, MouseButton::left});
    expect(dispatcher.pending() == 0 && view.model().palette.is_open(), "a query revision invalidates a retained old-row click before redraw");
    (void)frame(view);
    expect(!view.tree()->bounds(row_id) && view.tree()->bounds(view.model().palette.row_id("palette", "reset")),
        "actual rebuilt row ids reflect the new result revision without reusing a stale gesture");
}
void explicit_limits_rejected_dispatch_and_result_window() {
    CommandPaletteState state(9, commands(), {}, PaletteLimits{4, 4, 2});
    state.open();
    expect(state.set_query("12345") == CommandPaletteState::Result::rejected && state.query().empty(), "query byte limit rejects input without mutating the real field");
    expect(state.set_query(std::string("\xc3", 1)) == CommandPaletteState::Result::rejected && state.query().empty(), "invalid UTF-8 is rejected by the actual TextField buffer");
    expect(state.replace_commands({{"duplicate", "One", Action::of(Add{1})}, {"duplicate", "Two", Action::of(Add{2})}}) == false && state.size() == 4,
        "a rejected command-list replacement preserves the prior actual command registry");
    (void)state.handle(key(Key::down));
    expect(state.selection() == 2 && state.first_visible() == 1 && state.visible_count() == 2,
        "the bounded visible window follows the actual enabled selection");
    state.set_dispatch([](const Action&) { return false; });
    expect(state.activate("reset") == CommandPaletteState::Result::rejected && state.is_open() && !state.error().empty(),
        "rejected dispatch remains open and does not claim action completion");
    (void)state.set_query("zzzz"); expect(state.size() == 0 && state.handle(key(Key::enter)) == CommandPaletteState::Result::handled,
        "empty search results consume Enter without manufacturing a command");
    Dispatcher full(1); View<Model> view(std::in_place); connect(view, full); open(view);
    expect(full.post([] {}), "one explicit job fills the bounded real dispatcher");
    (void)view.dispatch(key(Key::enter)); expect(view.model().palette.is_open() && view.model().value == 7,
        "a full actual dispatcher cannot close the palette as if the command was accepted");
    (void)full.run_pending(1); (void)view.dispatch(key(Key::enter)); (void)full.run_pending(1);
    expect(view.model().value == 49 && !view.model().palette.is_open(), "the same real command can be accepted after the queue is drained");
}
void accessibility_uses_the_same_real_action_path() {
    Dispatcher dispatcher(16); View<Model> view(std::in_place); connect(view, dispatcher); open(view);
    auto root = div();
    view.update([&](Model& model, Context<Model>& context) { root = model.render(context); });
    ElementTree elements(root); elements.arrange({0, 0, 520, 420});
    Scene scene; std::string error; expect(elements.paint(scene, error), error.c_str());
    std::map<std::string, std::uint64_t> ids; std::uint64_t next = 1;
    const auto metadata = [&](const Element& element) -> std::optional<ElementAccessibilityMetadata> {
        auto [found, added] = ids.emplace(element.id(), next); if (added) ++next;
        if (const auto item = view.model().palette.accessibility(element, "palette", found->second)) return item;
        ElementAccessibilityMetadata item; item.id = found->second;
        item.role = element.kind() == Element::Kind::text ? AccessibilityRole::Label : AccessibilityRole::Group;
        return item;
    };
    auto snapshot = build_element_accessibility(root, elements, metadata);
    const auto row = view.model().palette.row_id("palette", "add");
    const auto node = ids.at(row);
    expect(snapshot.tree.find(node)->role == AccessibilityRole::Button && snapshot.tree.find(node)->label == "Add Forty Two",
        "actual command rows expose their supplied title and existing Button accessibility role");
    const auto factory = [&](std::string_view name, const AccessibilityAction& action) { return view.model().palette.accessibility_action(name, action); };
    const auto activated = dispatch_element_accessibility_action(elements, snapshot, AccessibilityActivate{node}, factory);
    expect(std::holds_alternative<std::monostate>(activated) && dispatcher.pending() == 1, "accessibility activation posts the actual application Action");
    (void)dispatcher.run_pending(16); expect(view.model().value == 49, "existing action handlers receive the same typed payload from accessibility");
    open(view);
    view.update([&](Model& model, Context<Model>& context) { root = model.render(context); });
    ElementTree current(root); current.arrange({0, 0, 520, 420});
    snapshot = build_element_accessibility(root, current, metadata);
    const auto query = ids.at("palette/query");
    const auto changed = dispatch_element_accessibility_action(current, snapshot, AccessibilityValueChange{query, "reset"}, factory);
    expect(std::holds_alternative<std::monostate>(changed) && view.model().palette.state()->query() == "reset",
        "the existing value-action bridge edits the same real query/filter state");
}
void real_focus_outside_and_structural_query_replacement() {
    Dispatcher dispatcher(16); View<Model> view(std::in_place); connect(view,dispatcher); open(view);
    const auto reset=view.model().palette.row_id("palette","reset");
    expect(view.focus(reset),"a visible result can receive actual keyboard focus");
    (void)frame(view);
    expect(view.tree()->focused_id()==reset && view.model().palette.state()->visible_at(
        *view.model().palette.state()->selection())->id=="reset","result focus highlights the same command without pulling focus to query");
    (void)view.dispatch(key(Key::enter));
    expect(dispatcher.run_pending(16)==1 && view.model().value==0,"Enter on the focused result dispatches its typed Reset action");
    (void)frame(view); open(view);
    expect(view.focus("open"),"another application control receives focus");
    (void)frame(view);
    expect(!view.model().palette.is_open() && view.tree()->focused_id()=="open",
        "blur outside closes without stealing the external focus");
    open(view);
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,{510,410},MouseButton::left});
    (void)frame(view);
    expect(!view.model().palette.is_open() && !dispatcher.pending(),"root outside-click observation closes without executing");
    open(view);
    expect(view.focus(view.model().palette.row_id("palette","reset")),"focus old revision row");
    view.update([](Model& model,Context<Model>& ctx) {
        (void)model.palette.state()->set_query("add"); ctx.notify();
    });
    (void)frame(view);
    expect(view.model().palette.is_open() && view.tree()->focused_id()=="palette/query",
        "query replacement requests a valid new query focus instead of treating a removed old row as window blur");
    auto lookup=view.model().palette.accessibility_lookup("palette",100);
    auto row=div().id(view.model().palette.row_id("palette","add"));
    const auto metadata=lookup(row);
    expect(metadata && metadata->id==104 && metadata->label=="Add Forty Two",
        "normal owned metadata uses command catalog identity across query revisions");
    view.update([](Model& model,Context<Model>& ctx) { (void)model.palette.state()->set_query("reset"); ctx.notify(); });
    auto replacement=view.model().palette.accessibility_lookup("palette",100);
    auto query=div().id("palette/query");
    expect(replacement(query)->value=="reset" && metadata->label=="Add Forty Two",
        "query metadata is refreshed while earlier owned snapshot data remains intact");
}
}
int main() {
    try {
        filtering_keyboard_actual_action_and_shared_state(); mouse_execution_and_stale_row_gesture();
        explicit_limits_rejected_dispatch_and_result_window(); accessibility_uses_the_same_real_action_path();
        real_focus_outside_and_structural_query_replacement();
        std::cout << "GPUI command palette element units\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
