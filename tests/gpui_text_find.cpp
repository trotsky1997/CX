#include "../support/cx/gpui/text_find_element.hpp"

#include <cassert>

using namespace cx::gpui;
namespace {
void literal_case_wrap_raw_ranges_and_grapheme_selection() {
    auto editor=std::make_shared<TextEditorState>(101);
    (void)editor->set_text("Alpha alpha ALPHA\n");
    (void)editor->set_selection(0,0);
    TextEditorFindState find(editor,102);
    assert(find.open(false) && find.set_query("alpha"));
    assert(find.matches().size()==3 && find.current()==0);
    assert(editor->selection().begin==0 && editor->selection().end==5);
    assert(find.step() && find.current()==1);
    assert(find.step() && find.current()==2);
    assert(find.step() && find.current()==0);
    assert(find.set_wrap(false));
    assert(!find.step(true) && find.current()==0 && find.status().find("Start of matches")!=std::string::npos);
    assert(find.set_match_case(true));
    assert(find.matches().size()==1 && find.matches().front().begin==6);
    assert(!find.set_query("\n"));
    assert(find.query()=="alpha" && find.matches().size()==1);
    (void)editor->set_text("e\xcc\x81 x");
    (void)editor->set_selection(0,0);
    assert(find.set_query("e"));
    assert(find.matches().size()==1 && find.matches().front().end==1);
    assert(editor->selection().begin==0 && editor->selection().end==3);
    assert(editor->text()=="e\xcc\x81 x");
    assert(find.close());
}
void bounded_matches_refresh_and_manual_editor_caret_are_consumed() {
    auto editor=std::make_shared<TextEditorState>(111);
    (void)editor->set_text("a a a a a");
    (void)editor->set_selection(0,0);
    TextEditorFindState find(editor,112,3,8);
    assert(find.open(false) && find.set_query("a"));
    assert(find.matches().size()==3 && find.truncated());
    assert(find.status().find("3+")!=std::string::npos);
    (void)editor->set_text("bb a");
    assert(find.refresh() && find.matches().size()==1 && !find.truncated() && !find.current());
    assert(find.step(true) && editor->selection().begin==3);
    (void)editor->set_selection(0,0);
    find.editor_changed(editor->last_change());
    assert(!find.current());
    assert(find.step() && editor->selection().begin==3);
    assert(!find.set_query("123456789") && find.query()=="a");
}
void normal_editor_view_query_keys_source_selection_and_close_focus() {
    auto editor=std::make_shared<TextEditorState>(121);
    (void)editor->set_text("return one;\nreturn two;\n");
    (void)editor->set_selection(0,0);
    auto find=std::make_shared<TextEditorFindState>(editor,122);
    View<SearchableTextEditorView> view(SearchableTextEditorView("doc",find));
    view.bind_keys({{"ctrl-f",Action::of(FindOpen{false}),"TextEditorFind"},
                   {"alt-down",Action::of(FindNext{}),"TextEditorFind"},
                   {"alt-up",Action::of(FindNext{true}),"TextEditorFind"}});
    Scene scene; std::string error;
    const auto draw=[&] {
        for(unsigned frame=0;frame<10;++frame) {
            scene.clear(); assert(view.draw(scene,{0,0,640,260},error) && error.empty() && scene.complete());
            if(!view.needs_frame()) return;
        }
        assert(false && "find editor layout did not settle");
    };
    draw(); assert(view.focus("doc/editor/input"));
    assert(view.dispatch(KeyEvent{Key::f,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    draw(); assert(find->is_open() && view.tree()->focused_id()=="doc/find/query");
    assert(view.dispatch(TextEvent{"return"}).handled);
    draw(); assert(find->matches().size()==2 && editor->selection().begin==0);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    draw(); assert(editor->selection().begin==12 && view.tree()->focused_id()=="doc/find/query");
    assert(view.dispatch(KeyEvent{Key::enter,true,static_cast<std::uint8_t>(Modifier::shift)}).handled);
    draw(); assert(editor->selection().begin==0);
    assert(view.dispatch(KeyEvent{Key::escape,true}).handled);
    draw(); assert(!find->is_open() && view.tree()->focused_id()=="doc/editor/input");
    assert(view.dispatch_action(Action::of(FindOpen{false})).handled); draw();
    assert(view.focus("doc/editor/input"));
    assert(view.dispatch(KeyEvent{Key::down,true,static_cast<std::uint8_t>(Modifier::alt)}).handled);
    draw(); assert(editor->selection().begin==12 && view.tree()->focused_id()=="doc/editor/input");
    assert(view.dispatch(TextEvent{"value"}).handled);
    draw(); assert(editor->text()=="return one;\nvalue two;\n" && find->matches().size()==1);
}
void normal_ax_query_and_buttons_use_the_same_match_state() {
    auto editor=std::make_shared<TextEditorState>(131);
    (void)editor->set_text("one two one"); (void)editor->set_selection(0,0);
    editor->set_read_only(true);
    auto find=std::make_shared<TextEditorFindState>(editor,132);
    assert(find->open(false));
    SearchableTextEditorElement component("ax",find);
    const auto root=component.render();
    ElementTree tree(root); tree.arrange({0,0,640,260});
    auto snapshot=build_element_accessibility(root,tree,component.accessibility(100));
    const auto query=103;
    assert(snapshot.tree.find(query)->role==AccessibilityRole::TextInput);
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        tree,snapshot,AccessibilityValueChange{query,"one"},text_find_accessibility_action)));
    assert(find->matches().size()==2 && editor->selection().begin==0 && editor->read_only());
    const auto next=106;
    assert(std::holds_alternative<std::monostate>(
        dispatch_element_accessibility_action(tree,snapshot,AccessibilityActivate{next})));
    assert(editor->selection().begin==8 && editor->text()=="one two one");
}
}
int main() {
    literal_case_wrap_raw_ranges_and_grapheme_selection();
    bounded_matches_refresh_and_manual_editor_caret_are_consumed();
    normal_editor_view_query_keys_source_selection_and_close_focus();
    normal_ax_query_and_buttons_use_the_same_match_state();
}
