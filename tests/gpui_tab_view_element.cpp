#include "../support/cx/gpui/tab_view_element.hpp"
#include "../support/cx/gpui/accessibility_win.hpp"

#include <cassert>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace cx::gpui;

namespace {
void draw(View<TabView>& view,Scene& scene) {
    scene.clear();
    std::string error;
    assert(view.draw(scene,{0,0,480,240},error));
    assert(error.empty() && scene.complete());
}
bool scene_text(const Scene& scene,const std::string& value) {
    for(const auto& command:scene.commands())
        if(const auto* text=std::get_if<DrawText>(&command);text && text->text==value) return true;
    return false;
}
void click(View<TabView>& view,Tabs::Id tab) {
    const auto bounds=view.tree()->bounds(tab_view_tab_id(view.model().key(),tab));
    assert(bounds && bounds->width>0 && bounds->height>0);
    const Point center{bounds->x+bounds->width/2,bounds->y+bounds->height/2};
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,center,MouseButton::left});
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::up,center,MouseButton::left}).handled);
}
struct ContentPage {
    std::string key,label;
    unsigned renders{};
    Element render() {
        ++renders;
        return div().id(key).size_full().flex_col()
            .child(text(label).id(key+"/text"))
            .child(div().id(key+"/control").size(80,28).focusable());
    }
};

void owning_pages_use_the_normal_layout_and_scene() {
    auto state=std::make_shared<TabViewState>();
    auto first=std::make_shared<ContentPage>(ContentPage{"first-page","Page A"});
    auto second=std::make_shared<ContentPage>(ContentPage{"second-page","Page B"});
    std::weak_ptr<ContentPage> owned_first=first;
    const auto a=state->open_view("First",first);
    const auto b=state->open_view("Second",second);
    assert(a && b && state->active()==b);
    assert(state->select(a));
    View<TabView> view(TabView("documents",state));
    Scene scene;
    draw(view,scene);
    assert(first->renders==1 && second->renders==0);
    assert(scene_text(scene,"Page A") && !scene_text(scene,"Page B"));
    const auto bar=view.tree()->bounds("documents/tab-list");
    const auto panel=view.tree()->bounds(tab_view_panel_id("documents",a));
    assert(bar && panel && panel->y>=bar->y+bar->height && panel->height>0);
    assert(!view.tree()->bounds(tab_view_panel_id("documents",b)));
    assert(view.tree()->bounds("first-page") && !view.tree()->bounds("second-page"));
    click(view,b);
    assert(state->active()==b && view.needs_frame());
    draw(view,scene);
    assert(first->renders==1 && second->renders==1);
    assert(view.tree()->focused_id()==tab_view_tab_id("documents",b));
    assert(scene_text(scene,"Page B") && !scene_text(scene,"Page A"));
    const auto old_first_x=view.tree()->bounds(tab_view_tab_id("documents",a))->x;
    assert(state->reorder(b,0));
    view.context().notify();
    draw(view,scene);
    assert(view.tree()->bounds(tab_view_tab_id("documents",b))->x==old_first_x);
    assert(view.tree()->focused_id()==tab_view_tab_id("documents",b));
    first.reset();
    assert(!owned_first.expired()); // The inactive renderer owns the page.
    assert(state->close(a));
    assert(owned_first.expired());
}

void selection_keyboard_actions_and_dispatcher_share_state() {
    auto state=std::make_shared<TabViewState>();
    const auto a=state->open("A",div().id("a-page").child(div().id("a-control").size(80,24).focusable()));
    const auto b=state->open("B",text("B content").id("b-page"));
    const auto c=state->open("C",text("C content").id("c-page"));
    assert(state->select(a));
    std::vector<TabSelectionChanged> changed;
    state->on_selection_changed([&](const TabSelectionChanged& event) { changed.push_back(event); });
    View<TabView> view(TabView("keys",state));
    Scene scene;
    draw(view,scene);
    assert(view.focus(tab_view_tab_id("keys",a)));
    assert(view.dispatch(KeyEvent{Key::right,true}).default_prevented);
    // Multiple key events before a frame use current selection, not old IDs.
    assert(view.dispatch(KeyEvent{Key::right,true}).handled);
    assert(state->active()==c && changed.size()==2);
    draw(view,scene);
    assert(view.tree()->focused_id()==tab_view_tab_id("keys",c));
    assert(view.dispatch(KeyEvent{Key::home,true}).handled);
    draw(view,scene);
    assert(state->active()==a);
    assert(view.focus("a-control"));
    assert(!view.dispatch(KeyEvent{Key::left,true}).handled);
    assert(state->active()==a); // Content arrows are not tab-bar arrows.
    assert(view.dispatch(KeyEvent{Key::tab,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    draw(view,scene);
    assert(state->active()==b);
    assert(view.dispatch(KeyEvent{Key::tab,true,Modifier::control|Modifier::shift}).handled);
    draw(view,scene);
    assert(state->active()==a);
    assert(view.dispatch_action(Action::of(SelectTab{c})).handled);
    draw(view,scene);
    assert(state->active()==c);
    assert(view.dispatch_action(Action::of(NextTab{})).handled);
    draw(view,scene);
    assert(state->active()==a);
    assert(view.dispatch_action(Action::of(PreviousTab{})).handled);
    draw(view,scene);
    assert(state->active()==c);
    const auto notifications=changed.size();
    assert(view.dispatch_action(Action::of(SelectTab{c})).handled);
    assert(changed.size()==notifications);
    assert(!view.dispatch_action(Action::of(SelectTab{999999})).handled);
    view.bind_keys({{"alt-right",Action::of(NextTab{}),"TabView"}});
    assert(view.dispatch(KeyEvent{Key::right,true,static_cast<std::uint8_t>(Modifier::alt)}).handled);
    draw(view,scene);
    assert(state->active()==a);
    Dispatcher dispatcher(4);
    assert(view.context().post(dispatcher,[c](TabView& self,Context<TabView>& cx) {
        assert(self.state()->select(c));
        cx.request_focus(tab_view_tab_id(self.key(),c));
        cx.notify();
    }));
    assert(state->active()==a && dispatcher.pending()==1);
    assert(dispatcher.run_pending(4)==1);
    draw(view,scene);
    assert(state->active()==c && view.tree()->focused_id()==tab_view_tab_id("keys",c));
}

void model_rules_and_empty_content_are_retained() {
    auto state=std::make_shared<TabViewState>();
    const auto a=state->open("A",text("A"));
    const auto b=state->open("B",text("B"));
    const auto c=state->open("Pinned",text("C"),true);
    assert(state->tabs().entries().front().id==c);
    assert(state->select(a) && state->close(a) && state->active()==c);
    assert(state->close(c) && state->active()==b);
    assert(state->close(b) && state->empty());
    assert(!state->next() && !state->select(0) && !state->close(999));
    View<TabView> view(TabView("empty",state));
    Scene scene;
    draw(view,scene);
    assert(view.tree()->bounds("empty/tab-list") && view.tree()->bounds("empty/empty"));
    assert(scene_text(scene,"No open tabs"));
    assert(!view.dispatch_action(Action::of(NextTab{})).handled);
    for(std::size_t i=0;i<Tabs::capacity;++i)
        assert(state->open("Owned "+std::to_string(i),text("content")));
    assert(!state->open("Overflow",text("overflow")) && state->size()==Tabs::capacity);
}

void accessibility_roles_selection_and_activation_use_the_same_elements() {
    auto state=std::make_shared<TabViewState>();
    const auto a=state->open("Alpha",text("A content").id("ax-content-a"));
    const auto b=state->open("Beta",text("B content").id("ax-content-b"));
    TabViewElement component("accessible",state);
    auto root=component.render();
    ElementTree tree(root);
    tree.arrange({0,0,480,240});
    const auto fallback=[](const Element& element)->std::optional<ElementAccessibilityMetadata> {
        ElementAccessibilityMetadata info;
        if(element.id()=="ax-content-a") info.id=10001;
        else if(element.id()=="ax-content-b") info.id=10002;
        else return std::nullopt;
        info.role=AccessibilityRole::Label;
        return info;
    };
    const TabViewAccessibilityIds ids(100);
    auto snapshot=build_element_accessibility(root,tree,component.accessibility(100,fallback));
    assert(snapshot.tree.find(ids.list())->role==AccessibilityRole::TabList);
    assert(snapshot.tree.find(ids.tab(a))->role==AccessibilityRole::Tab);
    assert(!snapshot.tree.find(ids.tab(a))->selected && snapshot.tree.find(ids.tab(b))->selected);
    assert(snapshot.tree.find(ids.panel(b))->role==AccessibilityRole::TabPanel);
    assert(!snapshot.tree.find(ids.panel(a)));
    const auto activated=dispatch_element_accessibility_action(tree,snapshot,AccessibilityActivate{ids.tab(a)});
    assert(std::holds_alternative<std::monostate>(activated) && state->active()==a);
    // Snapshots remain immutable. Rebuild against the newly selected layout.
    assert(snapshot.tree.find(ids.tab(b))->selected);
    assert(state->reorder(b,0));
    auto next_root=component.render();
    ElementTree next(next_root);
    next.arrange({0,0,480,240});
    auto selected=build_element_accessibility(next_root,next,component.accessibility(100,fallback));
    assert(selected.tree.find(ids.tab(a))->selected && !selected.tree.find(ids.tab(b))->selected);
    assert(selected.tree.find(ids.tab(a))->label=="Alpha");
    assert(selected.tree.find(ids.panel(a)) && !selected.tree.find(ids.panel(b)));
    static_assert(msaa_role(AccessibilityRole::TabList)==0x3c);
    static_assert(msaa_role(AccessibilityRole::Tab)==0x25);
    static_assert(msaa_role(AccessibilityRole::TabPanel)==0x26);
    assert((msaa_state(*selected.tree.find(ids.tab(a)))&0x00000002)!=0);
    assert((msaa_state(*selected.tree.find(ids.tab(a)))&0x00200000)!=0);
}

void construction_errors_are_explicit() {
    bool missing=false;
    try { (void)TabViewElement("missing",nullptr); }
    catch(const std::invalid_argument&) { missing=true; }
    assert(missing);
    TabViewStyle invalid;
    invalid.header_height=std::numeric_limits<float>::infinity();
    bool dimension=false;
    try { (void)TabViewElement("invalid",std::make_shared<TabViewState>(),invalid); }
    catch(const std::invalid_argument&) { dimension=true; }
    assert(dimension);
    bool overflow=false;
    try { (void)TabViewAccessibilityIds(1).panel(std::numeric_limits<Tabs::Id>::max()); }
    catch(const std::overflow_error&) { overflow=true; }
    assert(overflow);
}
void a_failed_content_frame_keeps_the_previous_layout() {
    auto state=std::make_shared<TabViewState>();
    const auto good=state->open("Good",text("Retained page").id("good-content"));
    const auto bad=state->open("Unavailable",[]()->Element {
        throw std::runtime_error("content render failed");
    });
    assert(state->select(good));
    View<TabView> view(TabView("failure",state));
    Scene scene;
    draw(view,scene);
    assert(view.dispatch_action(Action::of(SelectTab{bad})).handled);
    std::string error;
    assert(!view.draw(scene,{0,0,480,240},error));
    assert(error=="content render failed" && view.needs_frame());
    assert(view.tree()->bounds("good-content"));
    assert(scene_text(scene,"Retained page"));
}
}

int main() {
    owning_pages_use_the_normal_layout_and_scene();
    selection_keyboard_actions_and_dispatcher_share_state();
    model_rules_and_empty_content_are_retained();
    accessibility_roles_selection_and_activation_use_the_same_elements();
    construction_errors_are_explicit();
    a_failed_content_frame_keeps_the_previous_layout();
}
