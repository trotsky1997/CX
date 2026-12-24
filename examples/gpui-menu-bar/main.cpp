#include "../../support/cx/gpui/menu_bar_element.hpp"

#include <iostream>

int main() {
    using namespace cx::gpui;
    std::string executed;
    auto menu=std::make_shared<MenuBarState>(std::vector<MenuBarMenu>{
        {1,"View",{MenuItem::action("Sources","view.sources"),
            MenuItem::submenu("Tools",{MenuItem::action("Properties","view.properties")})}},
        {2,"Navigate",{MenuItem::action("All sources","sources.all")}}
    },std::vector<MenuCommand>{},[&](const Action& action) { executed=action.name; return true; });
    View<MenuBarView> view(MenuBarView("app-menu",menu));
    Scene scene; std::string error;
    const auto draw=[&] {
        for(unsigned frame=0;frame<8;++frame) {
            scene.clear();
            if(!view.draw(scene,{0,0,400,320},error)) { std::cerr<<error<<'\n'; return false; }
            if(!view.needs_frame()) return true;
        }
        return false;
    };
    if(!draw() || !view.focus(menu_bar_header_id("app-menu",1))) return 1;
    if(!view.dispatch(KeyEvent{Key::down,true}).handled || !draw()) return 1;
    if(!view.dispatch(KeyEvent{Key::down,true}).handled || !draw()) return 1;
    if(!view.dispatch(KeyEvent{Key::right,true}).handled || !draw()) return 1;
    if(!view.dispatch(KeyEvent{Key::enter,true}).handled || !draw()) return 1;
    std::cout<<"Accepted declared action: "<<executed
             <<"\nReturned focus: "<<view.tree()->focused_id()<<'\n';
}
