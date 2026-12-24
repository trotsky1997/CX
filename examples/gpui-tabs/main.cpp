#include "tabs_view.hpp"

#include <iostream>
#include <string>

int main() {
    using namespace cx::gpui;
    auto notebook=gpui_tabs_demo::make_notebook();
    View<TabView> view(gpui_tabs_demo::make_view(notebook));
    Scene scene;
    std::string error;
    if(!view.draw(scene,{0,0,640,360},error)) {
        std::cerr << error << '\n';
        return 1;
    }

    // Application work is posted to the existing UI-owner Dispatcher.
    // A window host can supply its normal wake callback through on_invalidate.
    Dispatcher dispatcher(8);
    if(!view.context().post(dispatcher,[notes=notebook.notes,id=notebook.document]
        (TabView& self,Context<TabView>& cx) {
            ++notes->revisions;
            (void)self.state()->select(id);
            cx.request_focus(tab_view_tab_id(self.key(),id));
            cx.notify();
        })) return 1;
    (void)dispatcher.run_pending(8);
    scene.clear();
    if(!view.draw(scene,{0,0,640,360},error)) {
        std::cerr << error << '\n';
        return 1;
    }
    std::cout << "Active tab: " << notebook.tabs->active()
              << "\nScene commands: " << scene.commands().size() << '\n';
}
