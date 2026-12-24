#include "panes_view.hpp"

#include <iostream>
#include <string>

int main() {
    using namespace cx::gpui;
    auto workspace=gpui_split_panes_demo::make_workspace();
    View<SplitPaneView> view(SplitPaneView("workspace",workspace));
    Scene scene;
    const auto draw=[&] {
        for(unsigned frame=0;frame<4;++frame) {
            scene.clear(); std::string error;
            if(!view.draw(scene,{0,0,800,420},error)) {
                std::cerr << error << '\n'; return false;
            }
            if(!view.needs_frame()) return true;
        }
        return false;
    };
    if(!draw()) return 1;
    const auto divider=view.tree()->bounds(split_view_divider_id("workspace"));
    if(!divider) return 1;
    const Point grip{divider->x+divider->width/2,divider->y+20};
    if(!view.dispatch(PointerEvent{PointerEvent::Kind::down,grip,MouseButton::left}).handled ||
       !view.dispatch(PointerEvent{PointerEvent::Kind::move,{300,20}}).handled || !draw()) return 1;
    if(!view.dispatch(PointerEvent{PointerEvent::Kind::up,{300,20},MouseButton::left}).handled || !draw()) return 1;
    if(!view.dispatch(KeyEvent{Key::left,true}).handled || !draw()) return 1;
    Dispatcher dispatcher(8);
    if(!view.context().post(dispatcher,[](SplitPaneView& self,Context<SplitPaneView>& cx) {
        (void)self.state()->set_axis(Axis::vertical);
        (void)self.state()->set_minimums(80,100);
        (void)self.state()->set_extent(180);
        cx.notify();
    })) return 1;
    (void)dispatcher.run_pending(8);
    if(!draw()) return 1;
    std::cout << "First pane: " << workspace->extent()
              << "\nOrientation: " << (workspace->model().axis==Axis::horizontal?"horizontal":"vertical")
              << "\nScene commands: " << scene.commands().size() << '\n';
}
