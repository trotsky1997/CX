#include "../support/cx/gpui/menu_bar_element.hpp"
#include "../support/cx/gpui/accessibility_win.hpp"

#include <cassert>

using namespace cx::gpui;
namespace {
struct Save { static constexpr std::string_view action_name="test.save"; int value{7}; };
std::shared_ptr<MenuBarState> state(std::vector<Action>& actions) {
    return std::make_shared<MenuBarState>(std::vector<MenuBarMenu>{
        {1,"File",{MenuItem::action("Disabled","disabled",{},false),MenuItem::separator(),
            MenuItem::submenu("Recent",{MenuItem::action("Workspace","save")}),
            MenuItem::action("Save","save","Ctrl+S",true,true)}},
        {2,"Edit",{MenuItem::action("Copy","copy")}},
        {3,"Disabled",{},false}},
        std::vector<MenuCommand>{{"save",Action::of(Save{})}},
        [&](const Action& action) { actions.push_back(action); return true; });
}
void model_navigation_typed_commands_rejection_and_ownership() {
    std::vector<Action> actions;
    auto menu=state(actions);
    assert(menu->open(1,"document"));
    assert(menu->model()->selected_index()==2);
    assert(menu->enter() && menu->model()->submenu_path().size()==1);
    assert(menu->activate() && !menu->open_menu());
    assert(actions.size()==1 && actions.front().get<Save>() && actions.front().get<Save>()->value==7);
    assert(menu->last_change().target=="document");
    assert(menu->open(1));
    assert(!menu->select_item(0));
    assert(menu->move_item(false) && menu->model()->selected_index()==3);
    assert(menu->move_header(false) && menu->open_menu()==2);
    menu->set_context({42,"Editor"});
    assert(menu->activate());
    assert(actions.back().name=="copy" && actions.back().get<MenuActionContext>()->target==42);
    menu->set_dispatch([](const Action&) { return false; });
    assert(menu->open(1) && menu->select_item(3));
    assert(!menu->activate() && menu->open_menu()==1 && !menu->error().empty());
    const auto old=menu->menus().front().label;
    assert(!menu->replace_menus({{1,"Duplicate",{}},{1,"Duplicate",{}}}));
    assert(menu->menus().front().label==old && menu->open_menu()==1);
}
void normal_view_keyboard_nested_focus_return_and_outside_close() {
    std::vector<Action> actions;
    auto menu=state(actions);
    View<MenuBarView> view(MenuBarView("app-menu",menu));
    Scene scene; std::string error;
    const auto draw=[&] {
        for(unsigned frame=0;frame<8;++frame) {
            scene.clear(); assert(view.draw(scene,{0,0,400,320},error) && error.empty() && scene.complete());
            if(!view.needs_frame()) return;
        }
        assert(false && "menu focus did not settle");
    };
    draw(); assert(view.focus(menu_bar_header_id("app-menu",1)));
    assert(view.dispatch(KeyEvent{Key::down,true}).handled); draw();
    assert(menu->open_menu()==1 && view.tree()->focused_id()=="app-menu/menu/1/item/2");
    assert(view.dispatch(KeyEvent{Key::right,true}).handled); draw();
    assert(menu->model()->submenu_path().size()==1);
    assert(view.tree()->focused_id()=="app-menu/menu/1/item/2/item/0");
    assert(view.dispatch(KeyEvent{Key::escape,true}).handled); draw();
    assert(menu->open_menu()==1 && menu->model()->submenu_path().empty());
    assert(view.dispatch(KeyEvent{Key::escape,true}).handled); draw();
    assert(!menu->open_menu() && view.tree()->focused_id()==menu_bar_header_id("app-menu",1));
    assert(view.dispatch_action(Action::of(MenuBarOpen{1,{}})).handled); draw();
    assert(view.dispatch(KeyEvent{Key::end,true}).handled); draw();
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled); draw();
    assert(actions.size()==1 && actions.front().get<Save>() && !menu->open_menu());
    assert(view.dispatch_action(Action::of(MenuBarOpen{2,{}})).handled); draw();
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,{380,300},MouseButton::left});
    draw(); assert(!menu->open_menu());
}
void tab_exit_blur_and_command_rejection_are_actual_host_routes() {
    std::vector<Action> actions;
    struct Host {
        std::shared_ptr<MenuBarState> menu;
        Element render(Context<Host>& cx) {
            auto bar=MenuBarElement("menu",menu);
            bar.tab_exit("content","before").on_changed(cx.listener(
                [](Host& host,const MenuBarChanged& event,Context<Host>& cx) {
                    const auto target=menu_bar_focus_id("menu",*host.menu,event);
                    if(!target.empty()) cx.request_focus(target);
                    cx.notify();
                }));
            auto root=div().id("host").size_full().flex_col()
                .child(div().id("before").h(24).focusable())
                .child(bar.render().shrink(0)).child(div().id("content").h(40).focusable());
            root.capture_input(cx.listener([](Host& host,const InputEvent& event,Context<Host>& cx) {
                if(host.menu->dismiss_outside(event)) cx.notify();
            }));
            return root;
        }
    };
    auto menu=state(actions);
    View<Host> view(Host{menu});
    Scene scene; std::string error;
    const auto draw=[&] {
        for(unsigned frame=0;frame<8;++frame) {
            scene.clear(); assert(view.draw(scene,{0,0,420,360},error));
            if(!view.needs_frame()) return;
        }
        assert(false);
    };
    draw(); assert(view.focus(menu_bar_header_id("menu",1)));
    assert(view.dispatch(KeyEvent{Key::down,true}).handled); draw();
    assert(view.dispatch(KeyEvent{Key::tab,true}).handled); draw();
    assert(!menu->open_menu() && view.tree()->focused_id()=="content");
    assert(view.focus(menu_bar_header_id("menu",1)));
    assert(view.dispatch(KeyEvent{Key::down,true}).handled); draw();
    assert(view.focus("before")); draw();
    assert(!menu->open_menu() && view.tree()->focused_id()=="before");
}
void long_menu_window_and_complete_native_accessibility() {
    std::vector<MenuItem> items;
    for(unsigned index=0;index<30;++index) items.push_back(MenuItem::action("Item "+std::to_string(index),"item"+std::to_string(index)));
    auto menu=std::make_shared<MenuBarState>(std::vector<MenuBarMenu>{{1,"Long",std::move(items)}});
    assert(menu->open(1));
    assert(menu->move_item(false,true,true));
    MenuBarElement component("ax",menu);
    const auto root=component.render();
    ElementTree tree(root); tree.arrange({0,0,400,450});
    assert(!tree.bounds("ax/menu/1/item/0") && tree.bounds("ax/menu/1/item/29"));
    auto snapshot=build_element_accessibility(root,tree,component.accessibility(100));
    std::uint64_t selected{};
    for(const auto& [id,route]:snapshot.routes) if(route.element_id=="ax/menu/1/item/29") selected=id;
    assert(selected && snapshot.tree.find(selected)->role==AccessibilityRole::MenuItem);
    assert(msaa_role(AccessibilityRole::MenuBar)==0x02 && msaa_role(AccessibilityRole::Menu)==0x0b);
    assert(msaa_role(AccessibilityRole::MenuItem)==0x0c);
    std::vector<Action> actions;
    menu->set_dispatch([&](const Action& action) { actions.push_back(action); return true; });
    assert(std::holds_alternative<std::monostate>(
        dispatch_element_accessibility_action(tree,snapshot,AccessibilityActivate{selected})));
    assert(actions.size()==1 && actions.front().name=="item29");
}
}
int main() {
    model_navigation_typed_commands_rejection_and_ownership();
    normal_view_keyboard_nested_focus_return_and_outside_close();
    tab_exit_blur_and_command_rejection_are_actual_host_routes();
    long_menu_window_and_complete_native_accessibility();
}
