#include "../support/cx/gpui/split_view_element.hpp"
#include "../support/cx/gpui/accessibility_win.hpp"

#include <cassert>
#include <cmath>
#include <memory>
#include <string>

using namespace cx::gpui;

namespace {
bool near(float a,float b) { return std::fabs(a-b)<0.001f; }
void draw(View<SplitPaneView>& view,Scene& scene,Rect viewport={0,0,500,300}) {
    for(unsigned frame=0;frame<4;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,viewport,error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "split layout feedback did not settle");
}
SplitView config() {
    SplitView value;
    value.first_extent=200; value.first_min=100; value.second_min=120; value.divider_width=8;
    return value;
}
std::shared_ptr<SplitViewState> make_state() {
    return std::make_shared<SplitViewState>(
        SplitPane("Files",text("First page")),SplitPane("Document",text("Second page")),config());
}

void actual_layout_scene_and_pointer_capture_consume_the_model() {
    auto state=make_state();
    View<SplitPaneView> view(SplitPaneView("workspace",state));
    Scene scene; draw(view,scene);
    const auto first=view.tree()->bounds(split_view_pane_id("workspace",true));
    const auto divider=view.tree()->bounds(split_view_divider_id("workspace"));
    const auto second=view.tree()->bounds(split_view_pane_id("workspace",false));
    assert(first && divider && second);
    assert(near(first->width,200) && near(divider->x,200) && near(divider->width,8));
    assert(near(second->x,208) && near(second->width,292));
    assert(near(state->first_bounds().width,first->width) && near(state->divider_bounds().x,divider->x));
    const Point grip{divider->x+4,divider->y+40};
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::down,grip,MouseButton::left}).handled);
    assert(state->model().dragging && view.tree()->interaction().explicit_pointer_capture);
    assert(view.tree()->focused_id()==split_view_divider_id("workspace"));
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::move,{300,40}}).handled);
    assert(near(state->extent(),296));
    draw(view,scene);
    assert(view.tree()->interaction().explicit_pointer_capture && state->model().dragging);
    assert(near(view.tree()->bounds(split_view_divider_id("workspace"))->x,296));
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::move,{-100,40}}).handled);
    assert(near(state->extent(),100));
    draw(view,scene);
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::up,{10000,40},MouseButton::left}).handled);
    assert(!state->model().dragging && !view.tree()->interaction().explicit_pointer_capture);
    draw(view,scene);
    assert(near(state->extent(),372) && near(state->second_bounds().width,120));
    const auto end=view.tree()->bounds(split_view_divider_id("workspace"));
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::down,{end->x+2,40},MouseButton::left}).handled);
    view.cancel_pointer();
    assert(!state->model().dragging && !view.tree()->interaction().explicit_pointer_capture);
}

void keyboard_orientation_and_undersized_bounds_use_existing_clamping() {
    auto state=make_state();
    View<SplitPaneView> view(SplitPaneView("keys",state));
    Scene scene; draw(view,scene);
    assert(view.focus(split_view_divider_id("keys")));
    assert(view.dispatch(KeyEvent{Key::left,true}).default_prevented);
    assert(near(state->extent(),192));
    assert(view.dispatch(KeyEvent{Key::right,true,static_cast<std::uint8_t>(Modifier::shift)}).handled);
    assert(near(state->extent(),224));
    assert(view.dispatch(KeyEvent{Key::home,true}).handled && near(state->extent(),100));
    assert(view.dispatch(KeyEvent{Key::end,true}).handled && near(state->extent(),372));
    draw(view,scene);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled && state->model().first_collapsed);
    draw(view,scene);
    assert(near(state->extent(),0) && near(state->second_bounds().width,492));
    assert(!view.tree()->bounds("keys/first/content"));
    assert(view.dispatch(KeyEvent{Key::space,true}).handled);
    draw(view,scene);
    assert(!state->model().first_collapsed && near(state->extent(),372));
    view.update([](SplitPaneView& self,Context<SplitPaneView>& cx) {
        assert(self.state()->set_axis(Axis::vertical)); cx.notify();
    });
    draw(view,scene);
    assert(near(view.tree()->bounds(split_view_divider_id("keys"))->y,172));
    assert(view.dispatch(KeyEvent{Key::up,true}).handled && near(state->extent(),164));
    assert(!view.dispatch(KeyEvent{Key::right,true}).handled);
    assert(view.dispatch(KeyEvent{Key::down,true}).handled && near(state->extent(),172));
    view.update([](SplitPaneView& self,Context<SplitPaneView>& cx) {
        assert(self.state()->set_axis(Axis::horizontal)); cx.notify();
    });
    draw(view,scene,{0,0,60,40});
    const auto first=state->first_bounds(),divider=state->divider_bounds(),second=state->second_bounds();
    assert(first.width>=0 && second.width>=0 && near(first.width+divider.width+second.width,60));
    assert(near(first.width,52) && near(second.width,0));
}

struct Page {
    std::string text;
    unsigned renders{};
    Element render() { ++renders; return cx::gpui::text(text); }
};
void pane_ownership_collapse_and_dispatcher_updates_are_real() {
    auto first=std::make_shared<Page>(Page{"Owned first"});
    std::weak_ptr<Page> owned=first;
    auto state=std::make_shared<SplitViewState>(
        SplitPane::own_view("Owned pane",first),SplitPane("Second",text("Second")),config());
    first.reset();
    assert(!owned.expired());
    View<SplitPaneView> view(SplitPaneView("owned",state));
    Scene scene; draw(view,scene);
    const auto renders=owned.lock()->renders;
    assert(view.dispatch_action(Action::of(SplitViewToggleFirst{})).handled);
    draw(view,scene);
    assert(owned.lock()->renders==renders && !view.tree()->bounds("owned/first/content"));
    const auto divider=view.tree()->bounds(split_view_divider_id("owned"));
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::down,{divider->x+2,20},MouseButton::left}).handled);
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::move,{150,20}}).handled);
    assert(!state->model().first_collapsed && near(state->extent(),148));
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::up,{150,20},MouseButton::left});
    draw(view,scene);
    assert(owned.lock()->renders>renders);
    Dispatcher dispatcher(4);
    assert(view.context().post(dispatcher,[](SplitPaneView& self,Context<SplitPaneView>& cx) {
        assert(self.state()->set_extent(250));
        self.state()->set_first(SplitPane("Replacement",text("Replacement")));
        cx.request_focus(split_view_divider_id(self.key())); cx.notify();
    }));
    assert(dispatcher.run_pending(4)==1);
    draw(view,scene);
    assert(owned.expired() && near(state->extent(),250));
    assert(view.tree()->focused_id()==split_view_divider_id("owned"));
    assert(!view.dispatch_action(Action::of(SplitViewSetExtent{-1})).handled);
}

void accessible_splitter_resizes_and_collapses_through_normal_actions() {
    auto state=make_state();
    SplitViewElement component("ax",state);
    auto root=component.render();
    ElementTree tree(root); tree.arrange({0,0,500,300});
    Scene scene; std::string error;
    assert(tree.paint(scene,error));
    auto snapshot=build_element_accessibility(root,tree,component.accessibility(100));
    assert(snapshot.tree.find(102)->role==AccessibilityRole::Splitter);
    assert(snapshot.tree.find(102)->label.find("vertical")!=std::string::npos);
    assert(std::stof(snapshot.tree.find(102)->value)==200);
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        tree,snapshot,AccessibilityValueChange{102,"250"},split_view_accessibility_action)));
    assert(near(state->extent(),250));
    assert(std::stof(snapshot.tree.find(102)->value)==200);
    auto next_root=component.render();
    ElementTree next(next_root); next.arrange({0,0,500,300});
    auto next_ax=build_element_accessibility(next_root,next,component.accessibility(100));
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        next,next_ax,AccessibilityActivate{102},split_view_accessibility_action)));
    assert(state->model().first_collapsed);
    auto collapsed_root=component.render();
    ElementTree collapsed(collapsed_root); collapsed.arrange({0,0,500,300});
    auto collapsed_ax=build_element_accessibility(collapsed_root,collapsed,component.accessibility(100));
    assert(!collapsed_ax.tree.find(101) && !collapsed_ax.tree.find(104));
    assert(collapsed_ax.tree.find(102) && collapsed_ax.tree.find(103));
    for(const std::string value:{"nan","-1","250junk"}) {
        assert(std::holds_alternative<AccessibilityActionError>(dispatch_element_accessibility_action(
            collapsed,collapsed_ax,AccessibilityValueChange{102,value},split_view_accessibility_action)));
        assert(state->model().first_collapsed);
    }
    static_assert(msaa_role(AccessibilityRole::Splitter)==0x15);
}
}

int main() {
    actual_layout_scene_and_pointer_capture_consume_the_model();
    keyboard_orientation_and_undersized_bounds_use_existing_clamping();
    pane_ownership_collapse_and_dispatcher_updates_are_real();
    accessible_splitter_resizes_and_collapses_through_normal_actions();
}
