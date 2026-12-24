#include "../support/cx/gpui/go_to_line_element.hpp"

#include <cassert>
#include <limits>

using namespace cx::gpui;
namespace {
const std::string source="first\ne\xcc\x81\t\xf0\x9f\x99\x82z\n";
void line_and_grapheme_column_positions_preserve_document_and_errors() {
    auto editor=std::make_shared<TextEditorState>(1001);
    (void)editor->set_text(source); (void)editor->set_selection(0,0);
    editor->set_read_only(true);
    TextEditorGoToLineState navigation(editor,1002);
    assert(navigation.go(2,2) && editor->caret()==9 && editor->selection().empty());
    assert(navigation.go(2,4) && editor->caret()==14);
    assert(navigation.go(2,5) && editor->caret()==15); // End-of-line caret.
    assert(!navigation.go(2,6) && editor->caret()==15 && navigation.is_open());
    assert(navigation.go(3,1) && editor->caret()==16);
    assert(!navigation.go(3,2) && editor->caret()==16);
    assert(!navigation.go(0) && !navigation.go(4));
    assert(!navigation.go(2,std::numeric_limits<std::size_t>::max()));
    assert(editor->text()==source && editor->read_only());
    assert(navigation.go(1));
    assert(navigation.go(2,2,true));
    assert(editor->anchor()==0 && editor->caret()==9 && editor->selection().size()==9);
}
void bounded_draft_parser_and_navigation_do_not_append_undo_edits() {
    auto editor=std::make_shared<TextEditorState>(1011);
    (void)editor->set_text(source); (void)editor->set_selection(0,0);
    TextEditorGoToLineState navigation(editor,1012);
    assert(navigation.open() && navigation.query()=="1");
    assert(navigation.set_query(" 2 : 3 ") && navigation.submit() && editor->caret()==10);
    for(const auto* query:{"0","-1","2:","2:2:2","999999999999999999999999999999999999"}) {
        assert(navigation.set_query(query) && !navigation.submit());
        assert(editor->caret()==10 && navigation.is_open() && !navigation.error().empty());
    }
    assert(!navigation.set_query(std::string(65,'1')));
    assert(!navigation.set_query("2\n3"));
    assert(navigation.go(2,2));
    assert(editor->insert("X")==TextEditorResult::changed);
    assert(editor->undo()==TextEditorResult::changed && editor->text()==source);
    assert(editor->caret()==9);
}
template<class Model> void draw(View<Model>& view,Scene& scene) {
    for(unsigned frame=0;frame<10;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,{0,0,640,300},error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "line navigation view did not settle");
}
void normal_editor_keys_invalid_draft_focus_and_find_selection_are_connected() {
    auto editor=std::make_shared<TextEditorState>(1021);
    (void)editor->set_text(source); (void)editor->set_selection(0,0);
    auto find=std::make_shared<TextEditorFindState>(editor,1022);
    auto navigation=std::make_shared<TextEditorGoToLineState>(editor,1023);
    View<NavigableTextEditorView> view(NavigableTextEditorView("source",find,navigation));
    view.bind_keys({{"ctrl-g",Action::of(GoToLineOpen{}),"TextEditorNavigation"},
                   {"ctrl-f",Action::of(FindOpen{false}),"TextEditorFind"}});
    Scene scene; draw(view,scene);
    assert(view.focus("source/editor/input"));
    assert(view.dispatch(KeyEvent{Key::g,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    draw(view,scene);
    assert(navigation->is_open() && view.tree()->focused_id()=="source/goto/query");
    assert(view.dispatch(TextEvent{"2:3"}).handled);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled); draw(view,scene);
    assert(editor->caret()==10 && !navigation->is_open() && view.tree()->focused_id()=="source/editor/input");
    assert(view.dispatch_action(Action::of(EditorGoToLine{99})).handled); draw(view,scene);
    assert(navigation->is_open() && !navigation->error().empty() && editor->caret()==10);
    assert(view.tree()->focused_id()=="source/goto/query");
    assert(view.dispatch(KeyEvent{Key::escape,true}).handled); draw(view,scene);
    assert(view.tree()->focused_id()=="source/editor/input" && editor->caret()==10);
    assert(find->open(false) && find->set_query("first"));
    view.update([](NavigableTextEditorView&,Context<NavigableTextEditorView>& cx) { cx.notify(); }); draw(view,scene);
    assert(find->current()==0 && editor->selection().size()==5);
    assert(view.dispatch_action(Action::of(EditorGoToLine{2,2})).handled); draw(view,scene);
    assert(!find->current() && find->is_open() && editor->caret()==9 && editor->text()==source);
}
void accessibility_query_and_go_button_use_the_same_navigation() {
    auto editor=std::make_shared<TextEditorState>(1031);
    (void)editor->set_text(source); (void)editor->set_selection(0,0);
    auto find=std::make_shared<TextEditorFindState>(editor,1032);
    auto navigation=std::make_shared<TextEditorGoToLineState>(editor,1033);
    assert(navigation->open());
    NavigableTextEditorElement component("source",find,navigation);
    const auto root=component.render();
    ElementTree tree(root); tree.arrange({0,0,640,300});
    auto snapshot=build_element_accessibility(root,tree,component.accessibility(100));
    assert(snapshot.tree.find(103)->role==AccessibilityRole::TextInput);
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        tree,snapshot,AccessibilityValueChange{103,"2:4"},go_to_line_accessibility_action)));
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        tree,snapshot,AccessibilityActivate{104})));
    assert(editor->caret()==14 && !navigation->is_open() && editor->text()==source);
}
}
int main() {
    line_and_grapheme_column_positions_preserve_document_and_errors();
    bounded_draft_parser_and_navigation_do_not_append_undo_edits();
    normal_editor_keys_invalid_draft_focus_and_find_selection_are_connected();
    accessibility_query_and_go_button_use_the_same_navigation();
}
