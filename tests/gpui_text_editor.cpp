#include "../support/cx/gpui/text_editor_element.hpp"
#include "../support/cx/gpui/text_editor_ime.hpp"

#include <cassert>
#include <expected>
#include <memory>
#include <string>

using namespace cx::gpui;

namespace {
TextEditorStyle style() {
    TextEditorStyle value;
    value.font_size=10; value.line_height=12; value.cell_width=6; value.padding=0;
    return value;
}
template<class T> void draw(View<T>& view,Scene& scene,Rect viewport={0,0,120,48}) {
    for(unsigned frame=0;frame<4;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,viewport,error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "editor focus/layout notification did not settle");
}
void navigation_uses_utf8_boundaries_lines_and_preferred_columns() {
    TextEditorState editor(1,style());
    assert(editor.set_text("alpha\nb\nlonger line")==TextEditorResult::changed);
    editor.layout({0,0,120,48}); editor.set_focused(true);
    assert(editor.set_selection(4,4)==TextEditorResult::handled);
    assert(editor.handle(KeyEvent{Key::down,true})==TextEditorResult::handled);
    assert(editor.caret()==7 && editor.caret_position().line==1);
    assert(editor.handle(KeyEvent{Key::down,true})==TextEditorResult::handled);
    assert(editor.caret()==12 && editor.visual_position().column==4);
    (void)editor.handle(KeyEvent{Key::up,true});
    assert(editor.caret()==7);
    (void)editor.handle(KeyEvent{Key::up,true});
    assert(editor.caret()==4);
    (void)editor.handle(KeyEvent{Key::down,true,static_cast<std::uint8_t>(Modifier::shift)});
    assert(editor.anchor()==4 && editor.caret()==7 && editor.selection().size()==3);
    (void)editor.handle(KeyEvent{Key::home,true});
    assert(editor.anchor()==6 && editor.caret()==6);
    (void)editor.handle(KeyEvent{Key::end,true});
    assert(editor.caret()==7);
    (void)editor.handle(KeyEvent{Key::home,true,static_cast<std::uint8_t>(Modifier::control)});
    assert(editor.caret()==0);
    (void)editor.handle(KeyEvent{Key::end,true,static_cast<std::uint8_t>(Modifier::control)});
    assert(editor.caret()==editor.text().size());
    assert(editor.set_text("\xC3\xA9x\n\tz")==TextEditorResult::changed);
    const auto caret=editor.caret();
    assert(editor.set_selection(1,1)==TextEditorResult::invalid_boundary && editor.caret()==caret);
    assert(editor.set_selection(0,0)==TextEditorResult::handled);
    (void)editor.handle(KeyEvent{Key::right,true});
    assert(editor.caret()==2);
    assert(editor.handle(KeyEvent{Key::backspace,true})==TextEditorResult::changed);
    assert(editor.text()=="x\n\tz");
    assert(editor.undo()==TextEditorResult::changed && editor.text()=="\xC3\xA9x\n\tz");
    assert(editor.undo(true)==TextEditorResult::changed && editor.text()=="x\n\tz");
}

void normal_view_focus_text_enter_undo_and_pointer_selection() {
    auto state=std::make_shared<TextEditorState>(2,style());
    assert(state->set_text("ab\ncd")==TextEditorResult::changed);
    assert(state->set_selection(0,0)==TextEditorResult::handled);
    View<TextEditorView> view(TextEditorView("notes",state));
    Scene scene; draw(view,scene);
    assert(!state->focused());
    assert(view.focus(text_editor_input_id("notes")));
    assert(state->focused() && view.needs_frame());
    draw(view,scene);
    assert(view.dispatch(TextEvent{"!"}).handled);
    assert(view.dispatch(KeyEvent{Key::enter,true}).default_prevented);
    assert(state->text()=="!\nab\ncd" && state->line_count()==3);
    assert(view.dispatch(KeyEvent{Key::home,true}).handled);
    assert(view.dispatch(TextEvent{"X"}).handled);
    assert(state->text()=="!\nXab\ncd");
    assert(view.dispatch(KeyEvent{Key::z,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    assert(state->text()=="!\nab\ncd");
    assert(view.dispatch(KeyEvent{Key::z,true,Modifier::control|Modifier::shift}).handled);
    assert(state->text()=="!\nXab\ncd");
    assert(view.dispatch_action(Action::of(TextEditorReplace{"abcd\nefgh"})).handled);
    assert(view.dispatch_action(Action::of(TextEditorSelection{0,0})).handled);
    draw(view,scene);
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,{6,6},MouseButton::left});
    assert(view.tree()->interaction().explicit_pointer_capture);
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::move,{18,18}}).handled);
    assert(state->selection().begin==1 && state->selection().end==8);
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::up,{200,100},MouseButton::left}).handled);
    assert(!view.tree()->interaction().explicit_pointer_capture);
    draw(view,scene);
    bool highlight=false;
    for(const auto& command:scene.commands())
        if(const auto* rect=std::get_if<DrawRect>(&command))
            highlight=highlight || (rect->color.r==50 && rect->color.g==90 && rect->bounds.height==12);
    assert(highlight);
    view.blur();
    assert(!state->focused());
}

void clipboard_operations_are_explicit_owned_bounded_and_readonly_safe() {
    TextEditorState editor(3,style(),32);
    assert(editor.set_text("abc\ndef")==TextEditorResult::changed);
    editor.set_focused(true);
    std::string clipboard="X\r\nY";
    unsigned reads=0,writes=0;
    editor.set_clipboard({
        [&](std::size_t limit)->std::expected<std::string,std::string> {
            ++reads; assert(limit==32); return clipboard;
        },
        [&](std::string_view value)->std::expected<void,std::string> {
            ++writes; clipboard=value; return {};
        }
    });
    assert(reads==0 && writes==0);
    assert(editor.set_selection(1,3)==TextEditorResult::handled);
    assert(editor.copy()==TextEditorResult::handled && clipboard=="bc" && writes==1);
    assert(editor.cut()==TextEditorResult::changed && editor.text()=="a\ndef" && writes==2);
    clipboard="X\r\nY";
    assert(editor.paste()==TextEditorResult::changed && reads==1 && editor.text()=="aX\nY\ndef");
    assert(editor.undo()==TextEditorResult::changed && editor.text()=="a\ndef");
    assert(editor.undo(true)==TextEditorResult::changed && editor.text()=="aX\nY\ndef");
    editor.set_read_only(true);
    const auto owned=editor.text();
    assert(editor.paste()==TextEditorResult::read_only && reads==1 && editor.text()==owned);
    assert(editor.insert("!")==TextEditorResult::read_only);
    editor.set_read_only(false);
    clipboard.assign(33,'x');
    assert(editor.paste()==TextEditorResult::too_large && editor.text()==owned);
    assert(editor.insert(std::string(1,static_cast<char>(0xff)))==TextEditorResult::invalid_utf8);
    assert(editor.text()==owned);
    editor.set_clipboard({{},[](std::string_view)->std::expected<void,std::string> {
        return std::unexpected(std::string("clipboard unavailable"));
    }});
    assert(editor.set_selection(0,1)==TextEditorResult::handled);
    assert(editor.cut()==TextEditorResult::clipboard_error && editor.text()==owned);
    assert(editor.last_error()=="clipboard unavailable");
}

struct EditorHost {
    std::shared_ptr<TextEditorState> editor;
    bool show{true};
    Element render(Context<EditorHost>& context) {
        auto root=div().id("host").size_full().flex_col();
        if(show) {
            auto component=TextEditorElement("editor",editor).h(48);
            component.on_changed(context.listener(
                [](EditorHost&,const TextEditorChanged&,Context<EditorHost>& cx) { cx.notify(); }));
            root.child(component.render());
        }
        return root.child(div().id("other").h(20).focusable());
    }
};
void ime_uses_existing_composition_and_real_focus_lifetime() {
    auto state=std::make_shared<TextEditorState>(4,style());
    assert(state->set_text("abc")==TextEditorResult::changed);
    {
        View<EditorHost> view(EditorHost{state});
        Scene scene; draw(view,scene,{0,0,120,80});
        assert(view.focus(text_editor_input_id("editor")));
        assert(view.dispatch_action(Action::of(TextEditorSelection{1,2})).handled);
        assert(view.dispatch_action(text_editor_ime_action({ImeKind::start,{}})).handled);
        assert(view.dispatch_action(text_editor_ime_action({ImeKind::update,{"\xC3\xA9",2}})).handled);
        assert(state->composing() && state->text()=="abc" && state->preedit()=="\xC3\xA9");
        draw(view,scene,{0,0,120,80});
        assert(view.focus("other"));
        assert(!state->focused() && !state->composing() && state->text()=="abc");
        assert(view.focus(text_editor_input_id("editor")));
        WindowEvent committed{WindowEventKind::text};
        committed.text="x\ny"; committed.text_cursor=3; committed.ime_committed=true;
        const auto committed_action=text_editor_ime_action(committed);
        assert(committed_action && view.dispatch_action(*committed_action).handled);
        assert(state->text()=="ax\nyc" && !state->composing());
        assert(view.dispatch_action(text_editor_ime_action({ImeKind::start,{}})).handled);
        assert(view.dispatch_action(text_editor_ime_action({ImeKind::update,{"draft",5}})).handled);
        view.update([](EditorHost& host,Context<EditorHost>& cx) { host.show=false; cx.notify(); });
        draw(view,scene,{0,0,120,80});
        assert(!state->composing() && !state->focused());
    }
    {
        View<TextEditorView> view(TextEditorView("closing",state));
        Scene scene; draw(view,scene);
        assert(view.focus(text_editor_input_id("closing")));
        assert(view.dispatch_action(text_editor_ime_action({ImeKind::start,{}})).handled);
        assert(state->composing());
    }
    assert(!state->composing() && !state->focused());
}

void scrolling_and_accessible_value_use_the_same_owned_text() {
    auto state=std::make_shared<TextEditorState>(5,style());
    std::string text;
    for(unsigned line=0;line<30;++line) text+="Line "+std::to_string(line)+"\n";
    assert(state->set_text(text)==TextEditorResult::changed);
    assert(state->set_selection(0,0)==TextEditorResult::handled);
    View<TextEditorView> view(TextEditorView("scrolling",state));
    Scene scene; draw(view,scene);
    assert(view.focus(text_editor_input_id("scrolling")));
    assert(view.dispatch(KeyEvent{Key::end,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    assert(state->scroll_offset().y>0);
    draw(view,scene);
    const auto before=state->scroll_offset().y;
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::wheel,{5,5},MouseButton::none,0,-12}).handled);
    draw(view,scene);
    assert(state->scroll_offset().y<before);
    assert(view.dispatch(KeyEvent{Key::end,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    assert(view.needs_frame());
    draw(view,scene);
    assert(state->scroll_offset().y==before);

    auto accessible=std::make_shared<TextEditorState>(6,style());
    assert(accessible->set_text("one\ntwo")==TextEditorResult::changed);
    TextEditorElement component("accessible",accessible,"Document");
    auto root=component.render();
    ElementTree tree(root); tree.arrange({0,0,120,48});
    Scene painted; std::string error;
    assert(tree.paint(painted,error));
    auto snapshot=build_element_accessibility(root,tree,component.accessibility(100));
    assert(snapshot.tree.find(101)->role==AccessibilityRole::TextInput);
    assert(snapshot.tree.find(101)->value=="one\ntwo");
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        tree,snapshot,AccessibilityValueChange{101,"new\nvalue"},text_editor_accessibility_action)));
    assert(accessible->text()=="new\nvalue");
    assert(snapshot.tree.find(101)->value=="one\ntwo");
    accessible->set_read_only(true);
    auto readonly_root=component.render();
    ElementTree readonly(readonly_root); readonly.arrange({0,0,120,48});
    auto readonly_ax=build_element_accessibility(readonly_root,readonly,component.accessibility(100));
    assert(std::holds_alternative<AccessibilityActionError>(dispatch_element_accessibility_action(
        readonly,readonly_ax,AccessibilityValueChange{101,"blocked"},text_editor_accessibility_action)));
    assert(accessible->text()=="new\nvalue");
}
}

int main() {
    navigation_uses_utf8_boundaries_lines_and_preferred_columns();
    normal_view_focus_text_enter_undo_and_pointer_selection();
    clipboard_operations_are_explicit_owned_bounded_and_readonly_safe();
    ime_uses_existing_composition_and_real_focus_lifetime();
    scrolling_and_accessible_value_use_the_same_owned_text();
}
