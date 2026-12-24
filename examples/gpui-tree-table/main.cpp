#include "../../support/cx/gpui/tree_table_element.hpp"

#include <iostream>
#include <string>

int main() {
    using namespace cx::gpui;
    auto variables=std::make_shared<TreeTableState>(
        std::vector<DataTableColumn>{{"Name",240,120,360},{"Value",180,80,300},{"Type",140,80,220}},
        std::vector<TreeTableRow>{
            {1,0,{"Locals","","scope"},true},
            {2,1,{"point","{12, 34}","Point"},false},
            {3,2,{"x","12","int"},true},
            {4,2,{"y","34","int"},true},
            {5,1,{"status","ready","string"},true}});
    View<TreeTableView> view(TreeTableView("locals",variables));
    Scene scene;
    const auto draw=[&] {
        for(unsigned frame=0;frame<8;++frame) {
            scene.clear(); std::string error;
            if(!view.draw(scene,{0,0,640,320},error)) {
                std::cerr<<error<<'\n'; return false;
            }
            if(!view.needs_frame()) return true;
        }
        return false;
    };
    if(!draw() || !view.dispatch_action(Action::of(TreeTableSelect{2})).handled || !draw()) return 1;
    if(!view.dispatch(KeyEvent{Key::right,true}).handled || !draw()) return 1;
    if(!view.dispatch(KeyEvent{Key::right,true}).handled || !draw()) return 1;
    Dispatcher dispatcher(4);
    if(!view.context().post(dispatcher,[](TreeTableView& model,Context<TreeTableView>& cx) {
        auto rows=model.state()->rows();
        for(auto& row:rows) if(row.id==3) row.cells[1]="13";
        std::string error;
        if(!model.state()->set_rows(std::move(rows),error)) throw std::runtime_error(error);
        cx.notify();
    })) return 1;
    (void)dispatcher.run_pending(4);
    if(!draw()) return 1;
    std::cout<<"Visible variables: "<<variables->visible_rows().size()
             <<"\nSelected ID: "<<variables->tree().selection().value_or(0)
             <<"\nScene commands: "<<scene.commands().size()<<'\n';
}
