#include "workbench_view.hpp"

#include <iostream>
#include <string>

int main() {
    using namespace cx::gpui;
    auto workspace=gpui_workbench_demo::make_workspace();
    View<DockWorkbench> view(DockWorkbench("ide",workspace.dock));
    Scene scene;
    const auto draw=[&] {
        for(unsigned frame=0;frame<16;++frame) {
            scene.clear(); std::string error;
            if(!view.draw(scene,{0,0,1100,760},error)) {
                std::cerr<<error<<'\n'; return false;
            }
            if(!view.needs_frame()) return true;
        }
        std::cerr<<"Workbench needs another layout frame\n"; return false;
    };
    if(!draw() || !view.focus(text_editor_input_id("main-source"))) return 1;
    if(!view.dispatch(TextEvent{"// Edited through the workbench's ElementTree\n"}).handled || !draw()) return 1;
    const auto saved=serialize_dock_layout(workspace.dock->snapshot());
    if(!view.dispatch_action(Action::of(DockMovePanel{"debug.variables",DockRegion::bottom,{}})).handled ||
       !draw()) return 1;
    if(!view.dispatch_action(Action::of(DockOpenPanel{"debug.breakpoints",{}})).handled || !draw()) return 1;
    Dispatcher dispatcher(4);
    if(!view.context().post(dispatcher,[saved](DockWorkbench& model,Context<DockWorkbench>& cx) {
        std::string error;
        if(!model.state()->restore(saved,error)) throw std::runtime_error(error);
        cx.request_focus(dock_panel_tab_id(model.key(),*model.state(),model.state()->active_panel()));
        cx.notify();
    })) return 1;
    (void)dispatcher.run_pending(4);
    if(!draw()) return 1;
    std::cout<<"Active panel: "<<workspace.dock->active_panel()
             <<"\nEditor lines: "<<workspace.editor->line_count()
             <<"\nScene commands: "<<scene.commands().size()
             <<"\nOwned layout snapshot:\n"<<serialize_dock_layout(workspace.dock->snapshot());
}
