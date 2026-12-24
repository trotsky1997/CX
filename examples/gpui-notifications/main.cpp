#include "../../support/cx/gpui/toast_element.hpp"

#include <iostream>

int main() {
    using namespace cx::gpui;
    using namespace std::chrono_literals;
    View<ToastView> view(std::in_place,"notifications",4);
    Scene scene; std::string error;
    if(!view.draw(scene,{0,0,480,220},error)) return 1;
    if(!view.dispatch_action(Action::of(ToastEnqueue{"Workspace saved",ToastSeverity::success,5s,true})).handled) return 1;
    if(!view.dispatch_action(Action::of(ToastEnqueue{"Debugger is paused",ToastSeverity::info,{},false})).handled) return 1;
    scene.clear();
    if(!view.draw(scene,{0,0,480,220},error)) return 1;
    Dispatcher dispatcher(4);
    if(!view.context().post(dispatcher,[](ToastView& model,Context<ToastView>& cx) {
        (void)model.tick(5s,cx); // Explicit elapsed budget; no timer/thread is installed.
    })) return 1;
    (void)dispatcher.run_pending(4);
    scene.clear();
    if(!view.draw(scene,{0,0,480,220},error)) return 1;
    std::cout<<"Remaining notifications: "<<view.model().queue().items().size()
             <<"\nScene commands: "<<scene.commands().size()<<'\n';
}
