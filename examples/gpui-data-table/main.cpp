#include "table_view.hpp"

#include <iostream>
#include <string>

int main() {
    using namespace cx::gpui;
    auto inventory=gpui_data_table_demo::make_inventory();
    View<DataTableView> view(gpui_data_table_demo::make_view(inventory));
    Scene scene;
    const auto draw=[&] {
        for(unsigned frame=0;frame<3;++frame) {
            scene.clear(); std::string error;
            if(!view.draw(scene,{0,0,640,276},error)) {
                std::cerr << error << '\n';
                return false;
            }
            if(!view.needs_frame()) return true;
        }
        return false;
    };
    if(!draw()) return 1;
    // Header clicks invoke the same model sort as this normal typed action.
    if(!view.dispatch_action(Action::of(DataTableSort{0,true})).handled) return 1;
    if(!draw()) return 1;
    Dispatcher dispatcher(8);
    if(!view.context().post(dispatcher,[](DataTableView& self,Context<DataTableView>& cx) {
        (void)self.state()->select(103);
        cx.request_focus(data_table_row_id(self.key(),103));
        cx.notify();
    })) return 1;
    (void)dispatcher.run_pending(8);
    if(!draw()) return 1;
    std::cout << "Rows: " << inventory->model().rows().size()
              << "\nSelected row: " << inventory->model().selected_id().value_or(0)
              << "\nScene commands: " << scene.commands().size() << '\n';
}
