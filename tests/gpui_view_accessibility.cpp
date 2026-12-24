#include "../support/cx/gpui/text_field_element.hpp"
#include "../support/cx/gpui/accessibility_win.hpp"

#include <cassert>

using namespace cx::gpui;
namespace {
struct SetQuery {
    static constexpr std::string_view action_name="fixture.set-query";
    std::string value;
};
struct Model {
    TextFieldElement field{1301,"draft"};
    unsigned clicks{};
    bool show_button{true};
    Element render(Context<Model>& cx) {
        auto root=div().id("root").size_full().flex_col();
        root.child(field.render(cx,"query").w_full().h(32));
        root.child(div().id("add").w(100).h(32).display(show_button)
            .on_click(cx.listener([](Model& self,const ClickEvent&,Context<Model>& cx) { ++self.clicks; cx.notify(); }))
            .child(text("Add").id("add/label")));
        root.on_action<SetQuery>(cx.listener([](Model& self,const SetQuery& value,Context<Model>& cx) {
            if(self.field.set_text(value.value)==TextField::Result::changed) cx.notify();
            else cx.propagate();
        }));
        return root;
    }
    ElementAccessibilityMetadataLookup accessibility() const {
        return [value=field.text()](const Element& element)->std::optional<ElementAccessibilityMetadata> {
            ElementAccessibilityMetadata item;
            if(element.id()=="root") { item.id=1; item.role=AccessibilityRole::Window; item.label="Input fixture"; }
            else if(element.id()=="query") {
                item.id=2; item.role=AccessibilityRole::TextInput; item.label="Query"; item.value=value;
                item.focusable=true; item.value_action=std::string(SetQuery::action_name);
            } else if(element.id()=="add") { item.id=3; item.role=AccessibilityRole::Button; item.label="Add"; item.focusable=true; }
            else if(element.id()=="add/label") { item.id=4; item.role=AccessibilityRole::Label; item.label="Add"; }
            else return std::nullopt;
            return item;
        };
    }
};
std::optional<Action> factory(std::string_view name,const AccessibilityAction& request) {
    const auto* change=std::get_if<AccessibilityValueChange>(&request);
    return name==SetQuery::action_name && change?std::optional<Action>{Action::of(SetQuery{change->value})}:std::nullopt;
}
void draw(View<Model>& view,Scene& scene) {
    for(unsigned frame=0;frame<10;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,{0,0,320,120},error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "AX fixture layout did not settle");
}
bool stale(const AccessibilityActionResult& result) {
    const auto* error=std::get_if<AccessibilityActionError>(&result);
    return error && error->code==AccessibilityActionErrorCode::StaleSnapshot;
}
void actual_drawn_frame_exports_without_an_extra_model_render() {
    View<Model> view(std::in_place);
    bool missing_frame=false;
    try { (void)view.accessibility_snapshot(view.model().accessibility()); }
    catch(const std::logic_error&) { missing_frame=true; }
    assert(missing_frame);
    Scene scene; draw(view,scene);
    const auto renders=view.render_count();
    const auto snapshot=view.accessibility_snapshot(view.model().accessibility());
    assert(view.render_count()==renders && snapshot.tree().find(2)->value=="draft");
    assert(snapshot.elements().routes.at(2).element_id=="query");
    assert(view.tree()->root().id()=="root");
    assert(std::holds_alternative<std::monostate>(view.dispatch_accessibility(
        snapshot,AccessibilityValueChange{2,"owned"},factory)));
    assert(view.model().field.text()=="owned" && view.needs_frame());
    assert(stale(view.dispatch_accessibility(snapshot,AccessibilityActivate{3})));
    draw(view,scene);
    const auto updated=view.accessibility_snapshot(view.model().accessibility());
    assert(updated.tree().find(2)->value=="owned");
    assert(std::holds_alternative<std::monostate>(view.dispatch_accessibility(updated,AccessibilityActivate{3})));
    assert(view.model().clicks==1 && view.tree()->focused_id()=="add");
}
void changed_removed_or_other_view_frames_never_dispatch_old_routes() {
    View<Model> view(std::in_place),other(std::in_place);
    Scene scene; draw(view,scene); draw(other,scene);
    const auto snapshot=view.accessibility_snapshot(view.model().accessibility());
    assert(stale(other.dispatch_accessibility(snapshot,AccessibilityActivate{3})));
    view.update([](Model& self,Context<Model>& cx) { self.show_button=false; cx.notify(); });
    assert(stale(view.dispatch_accessibility(snapshot,AccessibilityActivate{3})));
    draw(view,scene);
    assert(stale(view.dispatch_accessibility(snapshot,AccessibilityActivate{3})));
    const auto updated=view.accessibility_snapshot(view.model().accessibility());
    const auto absent=view.dispatch_accessibility(updated,AccessibilityActivate{3});
    const auto* error=std::get_if<AccessibilityActionError>(&absent);
    assert(error && error->code==AccessibilityActionErrorCode::MissingNode && !view.model().clicks);
}
void native_callback_has_current_frame_and_weak_view_lifetime() {
    AccessibilityActionCallback callback;
    AccessibilityNode node; node.id=3; node.role=AccessibilityRole::Button; node.enabled=true;
    {
        View<Model> view(std::in_place); Scene scene; draw(view,scene);
        const auto snapshot=view.accessibility_snapshot(view.model().accessibility());
        callback=view.accessibility_callback(snapshot,factory);
        assert(callback(node,AccessibilityActivate{3}) && view.model().clicks==1);
        assert(!callback(node,AccessibilityActivate{3}) && view.model().clicks==1);
        draw(view,scene);
        callback=view.accessibility_callback(view.accessibility_snapshot(view.model().accessibility()),factory);
    }
    assert(!callback(node,AccessibilityActivate{3}));
}
void native_snapshot_refresh_keeps_root_and_owns_replacement_callback() {
    View<Model> view(std::in_place); Scene scene; draw(view,scene);
    const auto first=view.accessibility_snapshot(view.model().accessibility());
    unsigned old_calls=0,new_calls=0;
    AccessibilitySnapshot native(first.tree(),[&](const AccessibilityNode&,const AccessibilityAction&) { ++old_calls; return true; });
    assert(native.dispatch(AccessibilityFocus{2}) && old_calls==1);
    view.update([](Model& self,Context<Model>& cx) { (void)self.field.set_text("new value"); cx.notify(); });
    draw(view,scene);
    const auto next=view.accessibility_snapshot(view.model().accessibility());
    assert(native.replace(next.tree(),[&](const AccessibilityNode&,const AccessibilityAction&) { ++new_calls; return true; }));
    assert(native.tree()->find(2)->value=="new value");
    assert(native.dispatch(AccessibilityFocus{2}) && old_calls==1 && new_calls==1);
    AccessibilityTree different;
    assert(different.replace({{50,0,AccessibilityRole::Window,{0,0,100,100},"Other root"}}));
    assert(!native.replace(different,{}) && native.tree()->root()->id==1);
    native.disconnect();
    assert(!native.dispatch(AccessibilityFocus{2}) && !native.replace(next.tree(),{}));
}
}
int main() {
    actual_drawn_frame_exports_without_an_extra_model_render();
    changed_removed_or_other_view_frames_never_dispatch_old_routes();
    native_callback_has_current_frame_and_weak_view_lifetime();
    native_snapshot_refresh_keeps_root_and_owns_replacement_callback();
}
