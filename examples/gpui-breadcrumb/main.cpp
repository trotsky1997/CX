#include "../../support/cx/gpui/breadcrumb_element.hpp"

#include <iostream>

int main() {
    using namespace cx::gpui;
    auto path=std::make_shared<BreadcrumbState>(std::vector<BreadcrumbItem>{
        {1,"Workspace","cx",true},{2,"CXDBG","cx/cxdbg",true},
        {3,"Sources","cx/cxdbg/src",true},{4,"main.cpp","cx/cxdbg/src/main.cpp",true}});
    std::string destination;
    path->on_navigate([&](const BreadcrumbChanged& event) {
        if(!event.path.empty()) destination=event.path.back().value;
    });
    View<BreadcrumbView> view(BreadcrumbView("location",path));
    Scene scene; std::string error;
    const auto draw=[&] {
        for(unsigned frame=0;frame<6;++frame) {
            scene.clear();
            if(!view.draw(scene,{0,0,640,36},error)) { std::cerr<<error<<'\n'; return false; }
            if(!view.needs_frame()) return true;
        }
        return false;
    };
    if(!draw() || !view.focus(breadcrumb_item_id("location",4))) return 1;
    if(!view.dispatch(KeyEvent{Key::left,true}).handled || !draw()) return 1;
    if(!view.dispatch(KeyEvent{Key::enter,true}).handled || !draw()) return 1;
    std::cout<<"Application navigation target: "<<destination
             <<"\nVisible path entries: "<<path->path().size()
             <<"\nScene commands: "<<scene.commands().size()<<'\n';
}
