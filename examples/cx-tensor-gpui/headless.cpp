// SPDX-License-Identifier: Apache-2.0
#include "application.hpp"
#include "assets.hpp"
#include <iostream>
int main() {
    using namespace cx_tensor_gpui_example;
    auto logger=std::make_shared<cx::logging::Logger>();
    auto logs=std::make_shared<cx::logging::RingSink>(64); (void)logger->add_sink(logs);
    ui::View<Workbench> view(std::in_place,application_assets(),logs,logger);
    view.update([](Workbench& app,ui::Context<Workbench>& context) {
        (void)app.complete(app.job_id,app.source->document_version(),compute_activation(app.source->text()));
        context.notify();
    });
    ui::Scene scene; std::string error;
    for(unsigned frame=0;frame<12;++frame) {
        scene.clear();
        if(!view.draw(scene,{0,0,1100,780},error)) { std::cerr<<error<<'\n'; return 1; }
        if(!view.needs_frame()) {
            const auto snapshot=view.accessibility_snapshot(view.model().accessibility());
            (void)snapshot;
            std::cout<<view.model().status<<"\nScene commands: "<<scene.commands().size()
                <<"\nOwning accessibility snapshot built\n";
            return 0;
        }
    }
    std::cerr<<"The view did not settle within the headless frame budget\n"; return 1;
}
