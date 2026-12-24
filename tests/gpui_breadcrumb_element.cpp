#include "../support/cx/gpui/breadcrumb_element.hpp"

#include <cassert>
#include <memory>
#include <string>

using namespace cx::gpui;
namespace {
std::vector<BreadcrumbItem> path() {
    return {{1,"Workspace","cx",true},{2,"cxdbg","cx/cxdbg",true},
            {3,"src","cx/cxdbg/src",true},{4,"main.cpp","cx/cxdbg/src/main.cpp",true}};
}
void owning_path_focus_navigation_and_prefix_callbacks() {
    auto original=path();
    BreadcrumbState state(original);
    original.back().label="Changed elsewhere";
    assert(state.path().back().label=="main.cpp" && state.current()==4 && state.focused()==4);
    BreadcrumbChanged retained;
    unsigned calls{};
    state.on_navigate([&](const BreadcrumbChanged& event) { retained=event; ++calls; });
    assert(state.move(BreadcrumbState::Direction::previous) && state.focused()==3);
    assert(state.current()==4 && state.path().size()==4 && calls==0);
    assert(state.activate(3) && state.current()==3 && state.path().size()==3 && calls==1);
    assert(retained.previous==4 && retained.current==3 && retained.path.back().value=="cx/cxdbg/src");
    assert(state.set_path(path()));
    assert(retained.path.size()==3 && retained.path.back().label=="src");
    const auto revision=state.revision();
    assert(!state.set_path({{1,"A","a",true},{1,"Duplicate","b",true}}));
    assert(state.revision()==revision && state.path().size()==4);
    auto disabled=path(); disabled[2].enabled=false;
    assert(state.set_path(std::move(disabled)));
    assert(state.focus(4) && state.move(BreadcrumbState::Direction::previous) && state.focused()==2);
    assert(!state.activate(3));
    assert(state.move(BreadcrumbState::Direction::first) && state.focused()==1);
    assert(!state.move(BreadcrumbState::Direction::previous));
}

void normal_view_keys_actions_scene_and_stable_identity() {
    auto state=std::make_shared<BreadcrumbState>(path());
    View<BreadcrumbView> view(BreadcrumbView("location",state));
    Scene scene; std::string error;
    const auto draw=[&] {
        for(unsigned frame=0;frame<6;++frame) {
            scene.clear(); assert(view.draw(scene,{0,0,640,36},error) && error.empty() && scene.complete());
            if(!view.needs_frame()) return;
        }
        assert(false && "breadcrumb focus did not settle");
    };
    draw();
    assert(view.focus(breadcrumb_item_id("location",4)));
    assert(view.dispatch(KeyEvent{Key::left,true}).handled);
    draw();
    assert(view.tree()->focused_id()==breadcrumb_item_id("location",3) && state->current()==4);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    draw();
    assert(state->current()==3 && state->path().size()==3);
    assert(view.tree()->bounds(breadcrumb_item_id("location",2)));
    assert(!view.tree()->bounds(breadcrumb_item_id("location",4)));
    assert(view.dispatch_action(Action::of(BreadcrumbSetPath{path()})).handled);
    draw();
    assert(view.dispatch_action(Action::of(BreadcrumbFocus{1})).handled);
    draw(); assert(view.tree()->focused_id()==breadcrumb_item_id("location",1));
    assert(view.dispatch(KeyEvent{Key::end,true}).handled);
    draw(); assert(view.tree()->focused_id()==breadcrumb_item_id("location",4));
    assert(!view.dispatch_action(Action::of(BreadcrumbActivate{99})).handled);
    assert(view.dispatch_action(Action::of(BreadcrumbActivate{2})).handled);
    draw(); assert(state->path().size()==2 && state->current()==2);
}

void accessibility_owns_labels_targets_and_activates_actual_ancestor() {
    auto state=std::make_shared<BreadcrumbState>(path());
    BreadcrumbElement component("ax",state);
    const auto root=component.render();
    ElementTree tree(root); tree.arrange({0,0,640,36});
    auto snapshot=build_element_accessibility(root,tree,component.accessibility(100));
    const auto ancestor=100+2+(2-1)*3;
    const auto current=100+2+(4-1)*3;
    assert(snapshot.tree.find(ancestor)->role==AccessibilityRole::Button);
    assert(snapshot.tree.find(ancestor)->value=="cx/cxdbg");
    assert(snapshot.tree.find(current)->selected);
    assert(std::holds_alternative<std::monostate>(
        dispatch_element_accessibility_action(tree,snapshot,AccessibilityActivate{ancestor})));
    assert(state->current()==2);
    // Snapshot data is owned and does not borrow the live path vector.
    assert(snapshot.tree.find(current)->value=="cx/cxdbg/src/main.cpp");
    BreadcrumbElement empty("empty",std::make_shared<BreadcrumbState>());
    const auto empty_root=empty.render();
    ElementTree empty_tree(empty_root); empty_tree.arrange({0,0,300,36});
    const auto empty_snapshot=build_element_accessibility(empty_root,empty_tree,empty.accessibility(1000));
    assert(empty_snapshot.tree.find(1001)->label=="No location");
}
}
int main() {
    owning_path_focus_navigation_and_prefix_callbacks();
    normal_view_keys_actions_scene_and_stable_identity();
    accessibility_owns_labels_targets_and_activates_actual_ancestor();
}
