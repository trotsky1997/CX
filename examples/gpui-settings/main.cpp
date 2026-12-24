#include "../../support/cx/gpui/settings_form_element.hpp"

#include <iostream>

int main() {
    using namespace cx::gpui;
    auto compiler=SettingsField::text("toolchain.compiler","CXC executable","cxc");
    compiler.section="Toolchain"; compiler.required=true;
    compiler.description="Explicit executable used for this workspace";
    auto backend=SettingsField::choice("toolchain.backend","Backend",
        {{1,"CXC native","native",true},{2,"MSVC","msvc",true}},1);
    backend.section="Toolchain";
    auto format=SettingsField::boolean("editor.format","Format on save",true);
    format.section="Editor";
    auto settings=std::make_shared<SettingsFormState>(std::vector<SettingsField>{compiler,backend,format});
    SettingsSnapshot saved;
    settings->on_apply([&](const SettingsSnapshot& values)->std::optional<std::string> {
        saved=values; return {}; // An application can persist its own chosen store here.
    });
    View<SettingsForm> view(SettingsForm("preferences",settings));
    Scene scene;
    const auto draw=[&] {
        for(unsigned frame=0;frame<12;++frame) {
            scene.clear(); std::string error;
            if(!view.draw(scene,{0,0,540,520},error)) { std::cerr<<error<<'\n'; return false; }
            if(!view.needs_frame()) return true;
        }
        return false;
    };
    if(!draw()) return 1;
    if(!view.dispatch_action(Action::of(SettingsSet{"toolchain.compiler",std::string("cxc-preview")})).handled ||
       !draw()) return 1;
    if(!view.dispatch_action(Action::of(SettingsApply{})).handled || !draw()) return 1;
    std::cout<<"Applied settings: "<<saved.size()<<"\nPending changes: "<<settings->dirty()
             <<"\nScene commands: "<<scene.commands().size()<<'\n';
}
