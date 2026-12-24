#include "../support/cx/gpui/settings_form_element.hpp"

#include <cassert>
#include <memory>
#include <string>

using namespace cx::gpui;
namespace {
std::shared_ptr<SettingsFormState> settings() {
    auto compiler=SettingsField::text("compiler.path","CXC executable","cxc");
    compiler.section="Toolchain"; compiler.description="Executable selected for local builds"; compiler.required=true;
    compiler.constraint=[](const SettingsValue& value)->std::optional<std::string> {
        if(std::get<std::string>(value).find("invalid")!=std::string::npos) return "Choose a supported compiler";
        return {};
    };
    auto format=SettingsField::boolean("editor.format","Format on save",false);
    format.section="Editor";
    auto backend=SettingsField::choice("compiler.backend","Backend",
        {{1,"Native","native",true},{2,"MSVC","msvc",true},{3,"Unavailable","none",false}},1);
    backend.section="Toolchain";
    return std::make_shared<SettingsFormState>(std::vector<SettingsField>{compiler,backend,format});
}
void draw(View<SettingsForm>& view,Scene& scene,Rect viewport={0,0,520,520}) {
    for(unsigned frame=0;frame<12;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,viewport,error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "settings layout did not settle");
}
void click(View<SettingsForm>& view,std::string_view id) {
    const auto bounds=view.tree()->clipped_bounds(id);
    assert(bounds && bounds->width>0 && bounds->height>0);
    const Point point{bounds->x+bounds->width/2,bounds->y+bounds->height/2};
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,point,MouseButton::left});
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::up,point,MouseButton::left});
}
void applied_and_draft_values_remain_owned_and_transactional() {
    auto state=settings();
    const auto saved=state->snapshot(false);
    assert(!state->dirty() && state->set("compiler.path",std::string("cxc-preview")));
    assert(state->dirty() && std::get<std::string>(*state->value("compiler.path",false))=="cxc");
    assert(std::get<std::string>(saved[0].value)=="cxc");
    assert(!state->set("compiler.path",true) && !state->set("compiler.backend",std::uint64_t{3}));
    assert(!state->set("compiler.path",std::string("line\nbreak")));
    assert(state->set("compiler.path",std::string{}));
    assert(!state->apply() && !state->issues().empty());
    assert(std::get<std::string>(*state->value("compiler.path",false))=="cxc");
    assert(state->set("compiler.path",std::string("invalid-choice")));
    assert(!state->apply() && state->issues().front().message=="Choose a supported compiler");
    assert(state->set("compiler.path",std::string("cxc-preview")));
    state->on_apply([](const SettingsSnapshot&)->std::optional<std::string> { return "Store is read-only"; });
    assert(!state->apply() && state->error()=="Store is read-only" && state->dirty());
    unsigned writes{};
    state->on_apply([&](const SettingsSnapshot& applied)->std::optional<std::string> {
        ++writes; assert(std::get<std::string>(applied.front().value)=="cxc-preview"); return {};
    });
    assert(state->apply() && writes==1 && !state->dirty());
    assert(state->apply() && writes==1);
    assert(state->set("editor.format",true) && state->revert());
    assert(!state->dirty() && !std::get<bool>(*state->value("editor.format")));
}
void real_text_checkbox_and_choice_events_update_the_same_draft() {
    auto state=settings();
    View<SettingsForm> view(SettingsForm("prefs",state));
    Scene scene; draw(view,scene);
    const auto text=settings_field_id("prefs","compiler.path")+"/input";
    assert(view.focus(text));
    (void)view.dispatch(KeyEvent{Key::a,true,static_cast<std::uint8_t>(Modifier::control)});
    assert(view.dispatch(TextEvent{"cxc-next"}).handled);
    draw(view,scene);
    assert(std::get<std::string>(*state->value("compiler.path"))=="cxc-next");
    assert(std::get<std::string>(*state->value("compiler.path",false))=="cxc");
    click(view,settings_field_id("prefs","editor.format")+"/input");
    draw(view,scene);
    assert(std::get<bool>(*state->value("editor.format")));
    const auto choice=settings_field_id("prefs","compiler.backend")+"/choice";
    assert(view.focus(combo_box_trigger_id(choice)));
    assert(view.dispatch(KeyEvent{Key::down,true}).handled);
    draw(view,scene);
    assert(view.tree()->focused_id()==combo_box_query_id(choice));
    assert(view.dispatch(TextEvent{"MSVC"}).handled); draw(view,scene);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled); draw(view,scene);
    assert(std::get<std::uint64_t>(*state->value("compiler.backend"))==2);
    click(view,"prefs/apply"); draw(view,scene);
    assert(!state->dirty() && std::get<bool>(*state->value("editor.format",false)));
    assert(view.dispatch_action(Action::of(SettingsSet{"editor.format",false})).handled);
    draw(view,scene);
    assert(state->dirty());
    assert(view.dispatch_action(Action::of(SettingsRevert{})).handled); draw(view,scene);
    assert(!state->dirty() && std::get<bool>(*state->value("editor.format")));
}
void scroll_focus_and_accessibility_use_normal_elements() {
    std::vector<SettingsField> fields;
    for(unsigned i=0;i<12;++i) fields.push_back(SettingsField::text("path"+std::to_string(i),"Path "+std::to_string(i),"cxc"));
    auto state=std::make_shared<SettingsFormState>(std::move(fields));
    View<SettingsForm> view(SettingsForm("many",state));
    Scene scene; draw(view,scene,{0,0,420,220});
    assert(view.focus(settings_field_id("many","path11")+"/input"));
    draw(view,scene,{0,0,420,220});
    assert(state->scroll_offset()>0);
    const auto shown=view.tree()->clipped_bounds(settings_field_id("many","path11")+"/input");
    assert(shown && shown->height>0);
    auto state2=settings();
    SettingsFormElement form("ax",state2);
    const auto root=form.render();
    ElementTree tree(root); tree.arrange({0,0,520,520});
    auto snapshot=build_element_accessibility(root,tree,form.accessibility(100));
    std::uint64_t checkbox{};
    for(const auto& [id,route]:snapshot.routes)
        if(route.element_id==settings_field_id("ax","editor.format")+"/input") checkbox=id;
    assert(checkbox && snapshot.tree.find(checkbox)->role==AccessibilityRole::Checkbox);
    assert(std::holds_alternative<std::monostate>(
        dispatch_element_accessibility_action(tree,snapshot,AccessibilityActivate{checkbox})));
    assert(std::get<bool>(*state2->value("editor.format")));
}
}
int main() {
    applied_and_draft_values_remain_owned_and_transactional();
    real_text_checkbox_and_choice_events_update_the_same_draft();
    scroll_focus_and_accessibility_use_normal_elements();
}
