// SPDX-License-Identifier: Apache-2.0
#include "application.hpp"
#include <iostream>

int main() {
    using namespace cx::gpui;
    auto app=preferences_example::open();
    if(!app) { std::cerr<<app.error()<<'\n'; return 1; }
    View<CapnpSettingsView> view(std::in_place,"preferences",app->model,app->preview);
    Scene scene;
    const auto draw=[&] {
        for(unsigned frame=0;frame<16;++frame) {
            scene.clear(); std::string error;
            if(!view.draw(scene,{0,0,980,560},error)) { std::cerr<<error<<'\n'; return false; }
            if(!view.needs_frame()) return true;
        }
        return false;
    };
    if(!draw()) return 1;
    const auto set=[&](SettingsSet action) {
        return view.dispatch_action(Action::of(std::move(action))).handled && draw();
    };
    if(!set({"compiler",std::string("cxc-next")}) || !set({"jobs",std::string("12")}) ||
       !set({"format",false})) return 1;
    if(!view.dispatch_action(Action::of(SettingsApply{})).handled || !draw() || app->model->form()->dirty())
        return 1;
    std::cout<<"Applied wire bytes: "<<app->model->message().size()
             <<"\nModel revision: "<<app->model->revision()
             <<"\nOwning RGBA preview bytes: "<<app->rgba_preview.rgba.size()
             <<"\nRetained Scene commands: "<<scene.commands().size()<<'\n';
}
