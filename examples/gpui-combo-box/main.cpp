#include "choice_view.hpp"

#include <iostream>
#include <string>

int main() {
    using namespace cx::gpui;
    auto choices=gpui_combo_box_demo::make_choices();
    choices->on_selection_changed([](const ComboBoxSelectionChanged& selected) {
        if(selected.item) std::cout << "Selection callback: " << selected.item->value << '\n';
    });
    View<ComboBoxView> view(gpui_combo_box_demo::make_view(choices));
    Scene scene;
    const auto draw=[&] {
        for(unsigned frame=0;frame<5;++frame) {
            scene.clear(); std::string error;
            if(!view.draw(scene,{0,0,320,360},error)) {
                std::cerr << error << '\n'; return false;
            }
            if(!view.needs_frame()) return true;
        }
        return false;
    };
    if(!draw() || !view.focus(combo_box_trigger_id("theme"))) return 1;
    if(!view.dispatch(KeyEvent{Key::down,true}).handled || !draw()) return 1;
    if(!view.dispatch(TextEvent{"az"}).handled || !draw()) return 1;
    if(!view.dispatch(KeyEvent{Key::enter,true}).handled || !draw()) return 1;
    Dispatcher dispatcher(4);
    if(!view.context().post(dispatcher,[](ComboBoxView& self,Context<ComboBoxView>& cx) {
        (void)self.state()->select(3);
        cx.notify();
    })) return 1;
    (void)dispatcher.run_pending(4);
    if(!draw()) return 1;
    const auto selected=choices->selected_item();
    std::cout << "Selected: " << (selected?selected->label:"none")
              << "\nScene commands: " << scene.commands().size() << '\n';
}
