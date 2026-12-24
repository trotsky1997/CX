#include "../support/cx/gpui/combo_box_element.hpp"
#include "../support/cx/gpui/accessibility_win.hpp"

#include <cassert>
#include <memory>
#include <string>
#include <vector>

using namespace cx::gpui;

namespace {
template<class T> void draw(View<T>& view,Scene& scene,Rect viewport={0,0,320,400}) {
    for(unsigned frame=0;frame<5;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,viewport,error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "combo focus/layout did not settle");
}
template<class T> void click(View<T>& view,const std::string& id) {
    const auto bounds=view.tree()->clipped_bounds(id);
    assert(bounds && bounds->width>0 && bounds->height>0);
    const Point center{bounds->x+bounds->width/2,bounds->y+bounds->height/2};
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,center,MouseButton::left});
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::up,center,MouseButton::left}).handled);
}
std::vector<ComboBoxItem> options() {
    return {{1,"Alpha","a"},{2,"Alpine disabled","disabled",false},{3,"Beta","b"},{4,"Gamma","g"}};
}

void owned_items_filter_commit_callback_and_focus_use_normal_view() {
    auto input=options();
    auto state=std::make_shared<ComboBoxState>(41,input);
    input[0].label="caller changed";
    assert(state->select(1));
    std::vector<ComboBoxSelectionChanged> selections;
    state->on_selection_changed([&](const ComboBoxSelectionChanged& event) { selections.push_back(event); });
    View<ComboBoxView> view(ComboBoxView("language",state));
    Scene scene; draw(view,scene);
    assert(!view.tree()->bounds(combo_box_query_id("language")));
    click(view,combo_box_trigger_id("language"));
    draw(view,scene);
    assert(state->is_open() && state->highlighted()==1);
    assert(view.tree()->focused_id()==combo_box_query_id("language"));
    assert(view.dispatch(TextEvent{"be"}).handled);
    draw(view,scene);
    assert(state->query()=="be" && state->filtered_size()==1 && state->highlighted()==3);
    assert(state->selected()==1 && selections.empty());
    assert(view.tree()->bounds(combo_box_option_id("language",3)));
    assert(!view.tree()->bounds(combo_box_option_id("language",1)));
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    draw(view,scene);
    assert(!state->is_open() && state->selected()==3 && selections.size()==1);
    assert(view.tree()->focused_id()==combo_box_trigger_id("language"));
    assert(selections[0].previous==1 && selections[0].selected==3 && selections[0].item);
    assert(selections[0].item->label=="Beta" && selections[0].item->value=="b");
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    draw(view,scene);
    assert(state->is_open() && state->highlighted()==3 && state->query().empty());
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    draw(view,scene);
    assert(state->selected()==3 && selections.size()==1);
    assert(!state->set_query("line\nbreak"));
    assert(!state->set_items({{9,"one",""},{9,"duplicate",""}}));
    assert(state->selected()==3 && state->items()[0].label=="Alpha");
    assert(state->set_items({{1,"Alpha","a"}}));
    assert(!state->selected() && selections.size()==2);
    assert(selections[0].item->label=="Beta"); // Callback payload owns strings.
}

void menu_navigation_skips_disabled_and_windows_stable_options() {
    auto state=std::make_shared<ComboBoxState>(42,options(),3);
    assert(state->select(1));
    View<ComboBoxView> view(ComboBoxView("navigation",state));
    Scene scene; draw(view,scene);
    assert(view.focus(combo_box_trigger_id("navigation")));
    assert(view.dispatch(KeyEvent{Key::down,true}).handled);
    draw(view,scene);
    assert(state->highlighted()==1);
    assert(view.dispatch(KeyEvent{Key::down,true}).handled && state->highlighted()==3);
    assert(view.dispatch(KeyEvent{Key::down,true}).handled && state->highlighted()==4);
    assert(view.dispatch(KeyEvent{Key::up,true}).handled && state->highlighted()==3);
    assert(view.dispatch(KeyEvent{Key::escape,true}).handled);
    draw(view,scene);
    assert(state->selected()==1 && !state->is_open());
    std::vector<ComboBoxItem> many;
    for(unsigned i=0;i<20;++i) many.push_back({i+1,"Item "+std::to_string(i),"value "+std::to_string(i)});
    assert(state->set_items(std::move(many)));
    assert(view.dispatch_action(Action::of(ComboBoxOpen{})).handled);
    draw(view,scene);
    for(unsigned step=0;step<5;++step) assert(view.dispatch(KeyEvent{Key::down,true}).handled);
    draw(view,scene);
    assert(state->highlighted()==6 && state->window_first()==3 && state->window_last()==6);
    const auto stable=combo_box_option_id("navigation",6);
    assert(view.tree()->bounds(stable) && !view.tree()->bounds(combo_box_option_id("navigation",1)));
    assert(view.dispatch_action(Action::of(ComboBoxSetQuery{"Item 5"})).handled);
    draw(view,scene);
    assert(state->filtered_size()==1 && view.tree()->bounds(stable));
    assert(view.dispatch_action(Action::of(ComboBoxSetQuery{"no match"})).handled);
    draw(view,scene);
    assert(!state->highlighted() && view.tree()->bounds("navigation/empty"));
    const auto selected=state->selected();
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    assert(state->is_open() && state->selected()==selected);
}

struct Host {
    std::shared_ptr<ComboBoxState> combo;
    Element render(Context<Host>& context) {
        auto element=ComboBoxElement("inside",combo);
        element.on_changed(context.listener([](Host&,const ComboBoxChanged& event,Context<Host>& cx) {
            if(event.kind==ComboBoxChanged::Kind::open || event.kind==ComboBoxChanged::Kind::query)
                cx.request_focus(combo_box_query_id("inside"));
            else if(event.kind==ComboBoxChanged::Kind::commit || event.kind==ComboBoxChanged::Kind::cancel)
                cx.request_focus(combo_box_trigger_id("inside"));
            cx.notify();
        }));
        return div().id("host").size_full().flex_col().child(element.render())
            .child(div().id("outside").h(28).focusable());
    }
};
void internal_focus_does_not_close_and_external_blur_does() {
    auto state=std::make_shared<ComboBoxState>(43,options());
    {
        View<Host> view(Host{state});
        Scene scene; draw(view,scene);
        click(view,combo_box_trigger_id("inside")); draw(view,scene);
        assert(state->is_open() && view.tree()->focused_id()==combo_box_query_id("inside"));
        assert(view.focus(combo_box_option_id("inside",3)));
        draw(view,scene);
        assert(state->is_open() && view.tree()->focused_id()==combo_box_option_id("inside",3));
        assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
        draw(view,scene);
        assert(state->selected()==3 && !state->is_open());
        click(view,combo_box_trigger_id("inside")); draw(view,scene);
        assert(view.focus("outside"));
        draw(view,scene);
        assert(!state->is_open() && view.tree()->focused_id()=="outside");
        assert(view.focus(combo_box_trigger_id("inside")));
        assert(view.dispatch_action(Action::of(ComboBoxOpen{})).handled);
        draw(view,scene);
        assert(state->is_open());
    }
    assert(!state->is_open());
}

void select_variant_and_accessibility_have_real_roles_and_actions() {
    auto state=std::make_shared<ComboBoxState>(44,options());
    View<ComboBoxView> select(select_view("select",state));
    Scene scene; draw(select,scene);
    assert(select.focus(combo_box_trigger_id("select")));
    assert(select.dispatch(KeyEvent{Key::space,true}).handled);
    draw(select,scene);
    assert(state->is_open() && !select.tree()->bounds(combo_box_query_id("select")));
    assert(select.tree()->focused_id()==combo_box_trigger_id("select"));
    assert(select.dispatch(KeyEvent{Key::down,true}).handled);
    assert(select.dispatch(KeyEvent{Key::escape,true}).handled);
    draw(select,scene);

    auto accessible=std::make_shared<ComboBoxState>(45,options());
    assert(accessible->select(1));
    ComboBoxElement component("ax",accessible);
    ComboBoxAccessibilityIds ids(100);
    auto root=component.render();
    ElementTree tree(root); tree.arrange({0,0,320,400});
    auto closed=build_element_accessibility(root,tree,component.accessibility(100));
    assert(closed.tree.find(ids.trigger())->role==AccessibilityRole::ComboBox);
    assert(!closed.tree.find(ids.trigger())->expanded && closed.tree.find(ids.trigger())->value=="Alpha");
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        tree,closed,AccessibilityActivate{ids.trigger()})));
    auto open_root=component.render();
    ElementTree open(open_root); open.arrange({0,0,320,400});
    Scene painted; std::string error;
    assert(open.paint(painted,error));
    auto opened=build_element_accessibility(open_root,open,component.accessibility(100));
    assert(opened.tree.find(ids.trigger())->expanded);
    assert(opened.tree.find(ids.list())->role==AccessibilityRole::ListBox);
    assert(opened.tree.find(ids.option(1))->role==AccessibilityRole::Option && opened.tree.find(ids.option(1))->selected);
    assert(std::holds_alternative<AccessibilityActionError>(dispatch_element_accessibility_action(
        open,opened,AccessibilityActivate{ids.option(2)})));
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        open,opened,AccessibilityValueChange{ids.query(),"be"},combo_box_accessibility_action)));
    auto filtered_root=component.render();
    ElementTree filtered(filtered_root); filtered.arrange({0,0,320,400});
    auto filtered_ax=build_element_accessibility(filtered_root,filtered,component.accessibility(100));
    assert(filtered_ax.tree.find(ids.option(3)) && !filtered_ax.tree.find(ids.option(1)));
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        filtered,filtered_ax,AccessibilityActivate{ids.option(3)})));
    assert(accessible->selected()==3 && !accessible->is_open());
    static_assert(msaa_role(AccessibilityRole::ComboBox)==0x2e);
    static_assert(msaa_role(AccessibilityRole::ListBox)==0x21);
    static_assert(msaa_role(AccessibilityRole::Option)==0x22);
    assert((msaa_state(*opened.tree.find(ids.trigger()))&0x00000200)!=0);
    assert((msaa_state(*closed.tree.find(ids.trigger()))&0x00000400)!=0);
}
}

int main() {
    owned_items_filter_commit_callback_and_focus_use_normal_view();
    menu_navigation_skips_disabled_and_windows_stable_options();
    internal_focus_does_not_close_and_external_blur_does();
    select_variant_and_accessibility_have_real_roles_and_actions();
}
