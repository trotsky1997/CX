#include "../support/cx/gpui/radio_group_element.hpp"
#include "../support/cx/gpui/accessibility_win.hpp"

#include <cassert>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace cx::gpui;

namespace {
using Direction = RadioGroupNavigate::Direction;

std::vector<RadioGroupItem> make_items() {
    return {{10, "Small", "small", true},
            {20, "Medium", "medium", false},
            {30, "Large", "large", true}};
}

void selection_and_callbacks() {
    RadioGroupState state(make_items(), 10);
    std::vector<RadioGroupSelectionChanged> events;
    int repaints = 0;
    state.on_selection_changed([&](const RadioGroupSelectionChanged& event) { events.push_back(event); });
    state.on_repaint([&] { ++repaints; });
    assert(state.selected() == 10);
    assert(state.value() == "small");
    assert(!state.choose(20));
    assert(!state.choose(99));
    assert(state.choose(10));
    assert(events.empty());
    assert(repaints == 0);
    assert(state.choose(30));
    assert(events.size() == 1);
    assert(events[0].previous == 10 && events[0].selected == 30);
    assert(events[0].previous_value == "small" && events[0].value == "large");
    assert(repaints == 1);
    assert(state.select(std::nullopt));
    assert(!state.selected() && !state.value());
    assert(events.size() == 2 && !events.back().value);
}

void navigation_and_disabled() {
    RadioGroupState state(make_items());
    assert(state.navigate(Direction::right) && state.selected() == 10);
    assert(state.navigate(Direction::down) && state.selected() == 30);
    assert(state.navigate(Direction::right) && state.selected() == 10);
    assert(state.navigate(Direction::left) && state.selected() == 30);
    assert(state.navigate(Direction::first) && state.selected() == 10);
    assert(state.navigate(Direction::last) && state.selected() == 30);
    state.set_enabled(false);
    assert(!state.choose(10));
    assert(!state.navigate(Direction::up));
    assert(state.selected() == 30);
    assert(state.select(10));
    state.set_enabled(true);
    assert(state.navigate(Direction::up) && state.selected() == 30);
    assert(state.set_items({{1, "Unavailable", "x", false}}));
    assert(!state.selected());
    assert(!state.navigate(Direction::first));
    assert(state.set_items({}));
    assert(!state.navigate(Direction::right));
}

void item_updates() {
    RadioGroupState state(make_items(), 10);
    std::vector<RadioGroupSelectionChanged> events;
    state.on_selection_changed([&](const RadioGroupSelectionChanged& event) { events.push_back(event); });
    const auto revision = state.revision();
    assert(!state.set_items({{1, "A", "a"}, {1, "B", "b"}}));
    assert(state.revision() == revision && state.selected() == 10);
    assert(state.set_items({{10, "Renamed", "new"}, {30, "Large", "large"}}));
    assert(state.selected() == 10 && state.value() == "new");
    assert(events.size() == 1);
    assert(events.back().previous_value == "small" && events.back().value == "new");
    assert(state.set_items({{10, "Renamed", "new", false}}));
    assert(!state.selected());
    assert(events.size() == 2 && !events.back().selected);
    bool threw = false;
    try { RadioGroupState invalid({{1, "A", "a"}, {1, "B", "b"}}); }
    catch (const std::invalid_argument&) { threw = true; }
    assert(threw);
    threw = false;
    try { RadioGroupState invalid(make_items(), 20); }
    catch (const std::invalid_argument&) { threw = true; }
    assert(threw);
}

void declarative_and_accessibility() {
    auto state = std::make_shared<RadioGroupState>(make_items(), 30);
    RadioGroupView view("size", "Size", state);
    auto root = view.render();
    assert(root.id() == "size");
    assert(root.kind() == Element::Kind::container);
    assert(root.child_elements().size() == 3);
    assert(root.child_elements()[0].id() == "size/item/10");
    assert(root.child_elements()[1].id() == "size/item/20");
    assert(!root.child_elements()[1].style().enabled);
    assert(root.child_elements()[2].kind() == Element::Kind::custom);
    auto nodes = view.accessibility();
    assert(nodes.size() == 4);
    assert(nodes[0].role == RadioGroupAccessibility::Role::radio_group);
    assert(nodes[0].label == "Size" && !nodes[0].checked.has_value());
    assert(nodes[1].role == RadioGroupAccessibility::Role::radio_button);
    assert(nodes[1].checked == false && nodes[1].enabled);
    assert(nodes[2].checked == false && !nodes[2].enabled);
    assert(nodes[3].checked == true && nodes[3].id == "size/item/30");
    assert(state->choose(10));
    nodes = view.accessibility();
    assert(nodes[1].checked == true && nodes[3].checked == false);
    state->set_enabled(false);
    nodes = view.accessibility();
    for (const auto& node : nodes) assert(!node.enabled);
    assert(!view.render().style().enabled);
    state.reset();
    assert(view.render().child_elements().size() == 3);
}

void reentrant_callback() {
    RadioGroupState state(make_items());
    std::vector<std::uint64_t> observed;
    state.on_selection_changed([&](const RadioGroupSelectionChanged& event) {
        assert(event.selected);
        observed.push_back(*event.selected);
        if (*event.selected == 10) state.select(30);
    });
    assert(state.choose(10));
    assert(state.selected() == 30);
    assert((observed == std::vector<std::uint64_t>{10, 30}));
}

void normal_view_keyboard_actions_and_accessibility() {
    auto state=std::make_shared<RadioGroupState>(make_items(),10);
    View<RadioGroupView> view(RadioGroupView("layout","Build layout",state));
    Scene scene; std::string error;
    assert(view.draw(scene,{0,0,260,140},error));
    assert(view.focus("layout/item/10"));
    assert(view.dispatch(KeyEvent{Key::down,true}).handled && state->selected()==30 && view.needs_frame());
    scene.clear(); assert(view.draw(scene,{0,0,260,140},error));
    assert(view.tree()->focused_id()=="layout/item/30");
    assert(view.dispatch(KeyEvent{Key::home,true}).handled && state->selected()==10);
    scene.clear(); assert(view.draw(scene,{0,0,260,140},error));
    assert(view.dispatch_action(Action::of(RadioGroupNavigate{Direction::last})).handled && state->selected()==30);
    assert(!view.dispatch_action(Action::of(RadioGroupChoose{20})).handled);
    RadioGroupElement component("ax","Size",state);
    auto root=component.render();
    ElementTree tree(root); tree.arrange({0,0,260,140});
    auto snapshot=build_element_accessibility(root,tree,component.accessibility(100));
    const auto* selected=snapshot.tree.find(131);
    assert(selected && selected->role==AccessibilityRole::RadioButton && selected->checked);
    assert(msaa_role(selected->role)==0x2d && (msaa_state(*selected)&0x10));
    assert(std::holds_alternative<std::monostate>(
        dispatch_element_accessibility_action(tree,snapshot,AccessibilityActivate{111})));
    assert(state->selected()==10);
    state->set_enabled(false);
    root=component.render();
    ElementTree disabled(root); disabled.arrange({0,0,260,140});
    auto disabled_snapshot=build_element_accessibility(root,disabled,component.accessibility(100));
    assert(std::holds_alternative<AccessibilityActionError>(
        dispatch_element_accessibility_action(disabled,disabled_snapshot,AccessibilityActivate{131})));
}

static_assert(std::is_same_v<decltype(RadioGroupChoose::action_name), const std::string_view>);
static_assert(RadioGroupNavigate::action_name == "gpui.radio.navigate");
} // namespace

int main() {
    selection_and_callbacks();
    navigation_and_disabled();
    item_updates();
    declarative_and_accessibility();
    reentrant_callback();
    normal_view_keyboard_actions_and_accessibility();
}
