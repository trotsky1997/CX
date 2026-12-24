#include "../support/cx/gpui/number_field_element.hpp"

#include <cassert>
#include <cmath>
#include <stdexcept>
#include <string>

using namespace cx::gpui;

int main() {
    NumberField field({-5.0, 5.0, 0.5}, 1.0, 17);
    assert(field.value() == 1.0);
    assert(field.set_value(9.0));
    assert(field.value() == 5.0);
    assert(!field.set_value(std::nan("")));
    assert(field.set_range({0.0, 3.0, 1.0}));
    assert(field.value() == 3.0);

    NumberFieldState state({-2.0, 2.0, 0.5}, 0.0, 18);
    assert(state.step(true));
    assert(state.value() == 0.5);
    assert(state.step(false));
    assert(state.value() == 0.0);
    assert(state.set_value(2.0));
    assert(!state.step(true));

    assert(state.set_value(-1.25));
    assert(state.value() == -1.25);
    assert(state.text() == "-1.250000");
    assert(!state.commit());

    bool invalid_range = false;
    try { NumberField bad({2.0, 1.0, 1.0}, 0.0); }
    catch (const std::invalid_argument&) { invalid_range = true; }
    assert(invalid_range);

    struct Model {
        int changes{};
        NumberField number{{0.0,10.0,1.0},2.0,21};
        Element render(Context<Model>& context) {
            return number.render(context, "quantity", [](Model& model, double) { ++model.changes; });
        }
    };
    View<Model> view(std::in_place);
    Scene scene;
    std::string error;
    assert(view.draw(scene, Rect{0, 0, 320, 48}, error));
    assert(error.empty());
    assert(view.tree() != nullptr);
    assert(view.tree()->focused_id().empty());
    assert(view.focus("quantity.input"));
    assert(view.dispatch(KeyEvent{Key::up,true}).handled);
    scene.clear();
    assert(view.draw(scene,{0,0,320,48},error));
    assert(view.model().number.value()==3 && view.model().changes==1);
    assert(view.dispatch(KeyEvent{Key::a,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    (void)view.dispatch(TextEvent{"7.5"});
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    assert(view.model().number.value()==7.5);
    scene.clear(); assert(view.draw(scene,{0,0,320,48},error));
    Element root;
    view.update([&](Model& model,Context<Model>& context) { root=model.render(context); });
    ElementTree tree(root); tree.arrange({0,0,320,48});
    auto snapshot=build_element_accessibility(root,tree,view.model().number.accessibility("quantity",100,"Quantity"));
    const auto* input=snapshot.tree.find(101);
    assert(input && input->role==AccessibilityRole::TextInput && input->value=="7.500000");
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        tree,snapshot,AccessibilityValueChange{101,"4.25"},number_field_accessibility_action)));
    assert(view.model().number.value()==4.25);
    assert(!number_field_accessibility_action(NumberFieldSetValue::action_name,AccessibilityValueChange{101,"nan"}));
    view.update([](Model& model,Context<Model>& cx) { model.number.set_enabled(false); cx.notify(); });
    scene.clear(); assert(view.draw(scene,{0,0,320,48},error));
    assert(!view.dispatch_action(Action::of(NumberFieldSetValue{9})).handled);
    assert(view.model().number.value()==4.25);

    return 0;
}
