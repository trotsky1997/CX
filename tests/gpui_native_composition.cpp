#include "../support/cx/gpui/platform_events.hpp"
#include "../support/cx/gpui/text_field_element.hpp"
#include "../support/cx/gpui/text_find_element.hpp"
#include "../support/cx/gpui/command_palette_element.hpp"
#include "../support/cx/gpui/x11_preedit.hpp"

#include <cassert>

using namespace cx::gpui;
namespace {
template<class Model> void draw(View<Model>& view,Scene& scene) {
    for(unsigned frame=0;frame<10;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,{0,0,640,420},error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "composition view layout did not settle");
}
WindowEvent native(WindowEventKind kind,std::string text={},std::size_t caret=0) {
    WindowEvent event{kind}; event.text=std::move(text); event.text_cursor=caret;
    event.ime_committed=kind==WindowEventKind::text; return event;
}
template<class Model> DispatchResult input(View<Model>& view,PlatformEventAdapter& adapter,const WindowEvent& event) {
    const auto translated=adapter.translate(event);
    assert(translated);
    return view.dispatch(*translated);
}
bool scene_contains(const Scene& scene,std::string_view text) {
    for(const auto& command:scene.commands())
        if(const auto* item=std::get_if<DrawText>(&command);item && item->text==text) return true;
    return false;
}
struct Inputs {
    TextFieldElement field{901,"abc"};
    std::shared_ptr<TextEditorState> editor=std::make_shared<TextEditorState>(902);
    unsigned edits{};
    Inputs() { (void)editor->set_text("abc\ndef"); (void)editor->set_selection(0,0); }
    Element render(Context<Inputs>& cx) {
        auto root=div().id("inputs").size_full().flex_col();
        root.child(field.render(cx,"field",[](Inputs& self,const std::string&) { ++self.edits; }).w_full().h(40).shrink(0));
        root.child(TextEditorElement("editor",editor).h(180).on_changed(
            cx.listener([](Inputs&,const TextEditorChanged&,Context<Inputs>& cx) { cx.notify(); })).render());
        root.child(div().id("other").h(30).focusable());
        return root;
    }
};
void native_owning_preedit_paints_then_commits_exactly_once() {
    View<Inputs> view(std::in_place); Scene scene; draw(view,scene);
    assert(view.focus("field"));
    view.update([](Inputs& self,Context<Inputs>& cx) {
        assert(self.field.state()->set_selection(1,2)==TextField::Result::handled); cx.notify();
    });
    PlatformEventAdapter adapter(NativeKeySet::win32);
    assert(input(view,adapter,native(WindowEventKind::ime_start)).handled);
    auto update=native(WindowEventKind::ime_update,"\xc3\xa9",2);
    const auto translated=adapter.translate(update); update.text="caller changed";
    assert(translated && std::get<CompositionEvent>(*translated).text=="\xc3\xa9");
    assert(view.dispatch(*translated).handled);
    draw(view,scene);
    assert(view.model().field.text()=="abc" && view.model().edits==0);
    assert(view.model().field.state()->composing() && scene_contains(scene,"a\xc3\xa9" "c"));
    assert(input(view,adapter,native(WindowEventKind::text,"\xc3\xa9",2)).handled);
    draw(view,scene);
    assert(view.model().field.text()=="a\xc3\xa9" "c" && view.model().edits==1);
    assert(!view.model().field.state()->composing());
    const auto before=view.model().field.text();
    (void)input(view,adapter,native(WindowEventKind::text,"x\ny",3));
    assert(view.model().field.text()==before && !view.model().field.state()->composing());
}
void composition_focus_loss_drops_the_old_commit_in_a_different_input() {
    View<Inputs> view(std::in_place); Scene scene; draw(view,scene);
    assert(view.focus("field"));
    PlatformEventAdapter adapter(NativeKeySet::win32);
    assert(input(view,adapter,native(WindowEventKind::ime_start)).handled);
    assert(input(view,adapter,native(WindowEventKind::ime_update,"pending",7)).handled);
    draw(view,scene);
    assert(view.focus("editor/input"));
    const auto editor_before=view.model().editor->text();
    const auto commit=adapter.translate(native(WindowEventKind::text,"pending",7));
    assert(commit && std::get<CompositionEvent>(*commit).continuation);
    (void)view.dispatch(*commit); draw(view,scene);
    assert(view.model().editor->text()==editor_before && view.model().field.text()=="abc");
    assert(!view.model().field.state()->composing() && !view.model().editor->composing());
}
void multiline_commit_uses_the_existing_editor_composition_and_undo() {
    View<Inputs> view(std::in_place); Scene scene; draw(view,scene);
    assert(view.focus("editor/input"));
    view.update([](Inputs& self,Context<Inputs>& cx) { (void)self.editor->set_selection(1,2); cx.notify(); });
    PlatformEventAdapter adapter(NativeKeySet::x11);
    assert(input(view,adapter,native(WindowEventKind::ime_start)).handled);
    assert(input(view,adapter,native(WindowEventKind::ime_update,"x\ny",3)).handled);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    assert(view.model().editor->text()=="abc\ndef");
    assert(input(view,adapter,native(WindowEventKind::text,"x\ny",3)).handled);
    draw(view,scene);
    assert(view.model().editor->text()=="ax\nyc\ndef" && !view.model().editor->composing());
    assert(view.dispatch(KeyEvent{Key::z,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    assert(view.model().editor->text()=="abc\ndef");
}
void find_query_preedit_is_visible_and_only_committed_text_changes_matches() {
    auto editor=std::make_shared<TextEditorState>(911);
    (void)editor->set_text("return one;\nreturn two;\n"); (void)editor->set_selection(0,0);
    auto find=std::make_shared<TextEditorFindState>(editor,912);
    View<SearchableTextEditorView> view(SearchableTextEditorView("find",find));
    Scene scene; draw(view,scene);
    assert(view.dispatch_action(Action::of(FindOpen{false})).handled); draw(view,scene);
    PlatformEventAdapter adapter(NativeKeySet::win32);
    assert(input(view,adapter,native(WindowEventKind::ime_start)).handled);
    assert(input(view,adapter,native(WindowEventKind::ime_update,"return",6)).handled);
    draw(view,scene);
    assert(find->query().empty() && find->matches().empty() && find->field().composing());
    assert(scene_contains(scene,"return"));
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled && find->is_open() && find->matches().empty());
    assert(input(view,adapter,native(WindowEventKind::text,"return",6)).handled);
    draw(view,scene);
    assert(find->query()=="return" && find->matches().size()==2 && editor->selection().begin==0);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled); draw(view,scene);
    assert(editor->selection().begin==12 && view.tree()->focused_id()=="find/find/query");
    assert(input(view,adapter,native(WindowEventKind::ime_start)).handled);
    assert(input(view,adapter,native(WindowEventKind::ime_update,"draft",5)).handled);
    assert(view.dispatch(KeyEvent{Key::escape,true}).handled); draw(view,scene);
    assert(find->is_open() && !find->field().composing() && find->query()=="return");
}
struct Palette {
    std::shared_ptr<unsigned> executions=std::make_shared<unsigned>(0);
    CommandPaletteElement palette{921,{{"reset","Reset",Action("app.reset")},{"open","Open",Action("app.open")}}};
    Palette() { palette.set_dispatch([count=executions](const Action&) { ++*count; return true; }); }
    Element render(Context<Palette>& cx) {
        return div().id("palette-host").size_full().flex_col()
            .child(div().id("opener").h(30).focusable()).child(palette.render(cx,"commands"));
    }
};
void palette_composition_enter_does_not_execute_the_previous_command() {
    View<Palette> view(std::in_place); Scene scene; draw(view,scene);
    view.update([](Palette& self,Context<Palette>& cx) { self.palette.open(cx,"commands","opener"); });
    draw(view,scene);
    PlatformEventAdapter adapter(NativeKeySet::x11);
    assert(input(view,adapter,native(WindowEventKind::ime_start)).handled);
    assert(input(view,adapter,native(WindowEventKind::ime_update,"reset",5)).handled);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    assert(view.model().palette.is_open() && *view.model().executions==0);
    assert(view.model().palette.state()->query().empty());
    assert(input(view,adapter,native(WindowEventKind::text,"reset",5)).handled); draw(view,scene);
    assert(view.model().palette.state()->query()=="reset" && view.model().palette.state()->size()==1);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled); draw(view,scene);
    assert(!view.model().palette.is_open() && *view.model().executions==1);
}
void bounded_xim_character_offsets_use_core_utf8_and_fallback_is_latin1() {
    X11PreeditBuffer preedit;
    assert(preedit.replace(0,0,"\xc3\xa9\xf0\x9f\x99\x82z",2));
    assert(preedit.caret()==6);
    assert(preedit.replace(1,1,"a",2));
    assert(preedit.text()=="\xc3\xa9" "az" && preedit.caret()==3);
    const auto original=preedit.text();
    assert(!preedit.replace(10,1,"x",0) && preedit.text()==original);
    assert(!preedit.replace(0,0,std::string(X11PreeditBuffer::max_bytes+1,'x'),0));
    assert(preedit.move_caret(1) && preedit.caret()==2);
    assert(x11_latin1_text("A\xe9\r\t")=="A\xc3\xa9");
    preedit.clear(); assert(preedit.text().empty() && preedit.caret()==0);
    TextField bounded(931,{},4); bounded.set_focused(true);
    assert(bounded.set_text("abc")==TextField::Result::changed);
    assert(bounded.set_selection(1,2)==TextField::Result::handled);
    assert(bounded.handle(CompositionEvent{CompositionEvent::Kind::start})==TextField::Result::handled);
    assert(bounded.handle(CompositionEvent{CompositionEvent::Kind::update,"xxx",3})==TextField::Result::too_large);
    assert(bounded.text()=="abc");
}
}
int main() {
    native_owning_preedit_paints_then_commits_exactly_once();
    composition_focus_loss_drops_the_old_commit_in_a_different_input();
    multiline_commit_uses_the_existing_editor_composition_and_undo();
    find_query_preedit_is_visible_and_only_committed_text_changes_matches();
    palette_composition_enter_does_not_execute_the_previous_command();
    bounded_xim_character_offsets_use_core_utf8_and_fallback_is_latin1();
}
