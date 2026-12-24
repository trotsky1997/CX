#include "../../support/cx/gpui.hpp"

#include <iostream>
#include <string>

namespace {
using namespace cx::gpui;
struct BuildOptions {
    NumberField jobs{{1,64,1},4,6001};
    ProgressElement progress{"Build progress",0.25f};
    Element render(Context<BuildOptions>& context) {
        auto number=jobs.render(context,"jobs",[](BuildOptions& self,double value) {
            (void)self.progress.set_label("Building with "+std::to_string(static_cast<int>(value))+" jobs");
        });
        auto bar=progress.render(); bar.id("build-progress").w_full().h(28);
        return div().id("build-options").size_full().flex_col().gap(8).p(8)
            .child(text("Parallel jobs").id("jobs-label"))
            .child(std::move(number)).child(std::move(bar));
    }
};
}

int main() {
    using namespace cx::gpui;
    View<BuildOptions> controls(std::in_place);
    Scene scene; std::string error;
    if(!controls.draw(scene,{0,0,360,140},error) || !controls.focus("jobs.input")) return 1;
    if(!controls.dispatch(KeyEvent{Key::up,true}).handled) return 1;
    controls.update([](BuildOptions& model,Context<BuildOptions>& cx) {
        model.progress.set_value(0.75f,cx);
    });
    scene.clear();
    if(!controls.draw(scene,{0,0,360,140},error)) return 1;
    View<ColorPickerElement> color(ColorPickerElement(rgb(0x3282d8),"accent"));
    Scene color_scene;
    if(!color.draw(color_scene,{0,0,360,220},error) || !color.focus("accent.green")) return 1;
    if(!color.dispatch(KeyEvent{Key::right,true}).handled) return 1;
    color_scene.clear();
    if(!color.draw(color_scene,{0,0,360,220},error)) return 1;
    std::cout<<"Jobs: "<<controls.model().jobs.value()
             <<"\nProgress: "<<controls.model().progress.value()
             <<"\nAccent: "<<color.model().hex_label()<<'\n';
}
