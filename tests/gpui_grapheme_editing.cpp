#include "../support/cx/gpui/text_editor_element.hpp"
#include "../support/cx/gpui/text_field.hpp"
#include "../support/cx/gpui/text_field_element.hpp"

#include <cassert>
#include <string>
#include <string_view>

using namespace cx::gpui;
namespace {
std::string bytes(std::u8string_view text) {
    return {reinterpret_cast<const char*>(text.data()),text.size()};
}
const auto accent=bytes(u8"e\u0301");
const auto toned=bytes(u8"\U0001f44d\U0001f3fd");
const auto joined=bytes(u8"\U0001f469\u200d\U0001f4bb");
const auto flag=bytes(u8"\U0001f1e8\U0001f1f3");

void core_clusters_are_actual_buffer_movement_and_deletion_units() {
    TextBuffer buffer;
    const auto content="A"+accent+toned+joined+flag+"Z";
    assert(buffer.set_text(content)==TextBuffer::Status::ok);
    std::size_t expected=1;
    assert(buffer.next_grapheme(0)==expected);
    expected+=accent.size(); assert(buffer.next_grapheme(1)==expected);
    expected+=toned.size(); assert(buffer.next_grapheme(1+accent.size())==expected);
    expected+=joined.size(); assert(buffer.next_grapheme(1+accent.size()+toned.size())==expected);
    assert(buffer.set_grapheme_selection(2,2)==TextBuffer::Status::invalid_boundary);
    // Low-level byte consumers retain their scalar-boundary API.
    assert(buffer.set_selection(2,2)==TextBuffer::Status::ok);
    assert(buffer.backspace() && buffer.text()=="A"+toned+joined+flag+"Z");
    assert(buffer.caret()==1 && buffer.undo() && buffer.text()==content);
    const auto at=1+accent.size()+toned.size();
    assert(buffer.set_grapheme_selection(at,at)==TextBuffer::Status::ok);
    assert(buffer.erase_forward() && buffer.text()=="A"+accent+toned+flag+"Z");
    assert(buffer.undo() && buffer.text()==content);
    const auto flag_end=content.size()-1;
    assert(buffer.set_grapheme_selection(flag_end,flag_end)==TextBuffer::Status::ok);
    assert(buffer.backspace() && buffer.text()=="A"+accent+toned+joined+"Z");
    assert(buffer.redo()==false); // A new edit discarded the earlier redo branch.
    assert(buffer.set_text("x\r\n"+accent,TextBuffer::NewlineMode::normalize_crlf)==TextBuffer::Status::ok);
    assert(buffer.text()=="x\n"+accent && buffer.backspace() && buffer.text()=="x\n");
    assert(buffer.backspace() && buffer.text()=="x");
    assert(buffer.set_text(bytes(u8"\u0301x"))==TextBuffer::Status::ok);
    assert(buffer.set_grapheme_selection(0,0)==TextBuffer::Status::ok);
    assert(buffer.insert("a")==TextBuffer::Status::ok);
    buffer.align_grapheme_selection();
    assert(buffer.caret()==accent.size()); // Inserted base joins the following mark.
}

void layout_wrap_and_hit_cells_never_split_supported_clusters() {
    const auto content=accent+joined+"\t"+flag;
    TextLayout layout(content,0,4);
    assert(layout.rows().size()==1 && layout.rows().front().cells==6);
    assert(layout.byte_to_position(1).byte_offset==0);
    assert(layout.byte_to_position(accent.size()+4).byte_offset==accent.size());
    assert(layout.position_to_byte(0,1)==accent.size());
    assert(layout.position_to_byte(0,2)==accent.size());
    assert(layout.position_to_byte(0,3)==accent.size()+joined.size());
    assert(layout.position_to_byte(0,4)==accent.size()+joined.size()+1);
    TextLayout wrapped(accent+joined+"x",2);
    assert(wrapped.rows().size()==3);
    assert(wrapped.rows()[0].byte_end==accent.size() && wrapped.rows()[1].cells==2);
    assert(wrapped.byte_to_position(accent.size()).row==1);
    TextLayout lines("a\r\n"+accent+"\n"+joined);
    assert(lines.rows().size()==3 && lines.byte_to_position(2).row==0);
    assert(lines.position_to_byte(1,1)==3+accent.size());
    const auto mark_after_line=std::string("a\n")+bytes(u8"\u0301b");
    const GraphemeText line_boundaries(mark_after_line);
    assert(line_boundaries.boundary(2));
    assert(line_boundaries.next(1)==2);
}

void single_line_field_keys_selection_ime_and_pointer_use_graphemes() {
    WidgetStyle style; style.padding=0; style.font_size=14;
    TextField field(71,style); field.set_cell_width(10); field.layout({0,0,200,30}); field.set_focused(true);
    assert(field.set_text(accent+joined+"x")==TextField::Result::changed);
    assert(field.set_selection(0,0)==TextField::Result::handled);
    assert(field.handle(KeyEvent{Key::right,true})==TextField::Result::handled && field.caret()==accent.size());
    assert(field.handle(KeyEvent{Key::right,true,static_cast<std::uint8_t>(Modifier::shift)})==TextField::Result::handled);
    assert(field.selection().size()==joined.size());
    assert(field.handle(KeyEvent{Key::backspace,true})==TextField::Result::changed);
    assert(field.text()==accent+"x");
    assert(field.handle(KeyEvent{Key::z,true,static_cast<std::uint8_t>(Modifier::control)})==TextField::Result::changed);
    assert(field.text()==accent+joined+"x");
    assert(field.set_selection(1,1)==TextField::Result::invalid_utf8);
    assert(field.hit_test(15)==accent.size());
    assert(field.hit_test(26)==accent.size()+joined.size());
    assert(field.set_selection(0,0)==TextField::Result::handled);
    assert(field.begin_composition()==TextField::Result::handled);
    assert(field.update_composition(toned,toned.size())==TextField::Result::handled);
    assert(field.commit_composition()==TextField::Result::changed && field.caret()==toned.size());
    assert(field.handle(KeyEvent{Key::backspace,true})==TextField::Result::changed);
    assert(field.text()==accent+joined+"x");
}

void retained_single_line_element_focus_and_selection_notify_the_real_view() {
    struct Host {
        TextFieldElement field{91};
        Host() {
            (void)field.set_text(accent+joined+"x");
            (void)field.state()->set_selection(0,0);
        }
        Element render(Context<Host>& cx) { return field.render(cx,"single"); }
    };
    View<Host> view(std::in_place);
    Scene scene; std::string error;
    assert(view.draw(scene,{0,0,300,40},error));
    assert(view.focus("single"));
    scene.clear(); assert(view.draw(scene,{0,0,300,40},error));
    assert(!view.needs_frame());
    assert(view.dispatch(KeyEvent{Key::right,true}).handled);
    assert(view.needs_frame() && view.model().field.state()->caret()==accent.size());
    scene.clear(); assert(view.draw(scene,{0,0,300,40},error));
    assert(view.dispatch(KeyEvent{Key::right,true,static_cast<std::uint8_t>(Modifier::shift)}).handled);
    assert(view.model().field.state()->selection().size()==joined.size());
    assert(view.dispatch(KeyEvent{Key::delete_key,true}).handled);
    assert(view.model().field.text()==accent+"x");
}

void multiline_editor_normal_scene_keys_and_clipboard_preserve_clusters() {
    auto state=std::make_shared<TextEditorState>(81);
    assert(state->set_text(accent+"Z\n"+joined+"ab\n"+flag)==TextEditorResult::changed);
    assert(state->set_selection(accent.size(),accent.size())==TextEditorResult::handled);
    View<TextEditorView> view(TextEditorView("unicode",state));
    Scene scene;
    const auto draw=[&] {
        for(unsigned frame=0;frame<8;++frame) {
            scene.clear(); std::string error;
            assert(view.draw(scene,{0,0,400,180},error) && error.empty() && scene.complete());
            if(!view.needs_frame()) return;
        }
        assert(false && "text layout did not settle");
    };
    draw(); assert(view.focus(text_editor_input_id("unicode")));
    assert(view.dispatch(KeyEvent{Key::down,true}).handled);
    draw(); const auto second_begin=accent.size()+2;
    assert(state->caret()==second_begin);
    assert(view.dispatch(KeyEvent{Key::right,true}).handled);
    draw(); assert(state->caret()==second_begin+joined.size());
    assert(view.dispatch(KeyEvent{Key::left,true,static_cast<std::uint8_t>(Modifier::shift)}).handled);
    draw(); assert(state->selection().size()==joined.size());
    std::string clipboard;
    state->set_clipboard({
        [&](std::size_t)->std::expected<std::string,std::string> { return clipboard; },
        [&](std::string_view value)->std::expected<void,std::string> { clipboard=value; return {}; }});
    assert(view.dispatch(KeyEvent{Key::x,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    draw(); assert(clipboard==joined && state->text()==accent+"Z\nab\n"+flag);
    assert(view.dispatch(KeyEvent{Key::v,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    draw(); assert(state->text()==accent+"Z\n"+joined+"ab\n"+flag);
    const auto before=state->caret();
    assert(state->set_selection(second_begin,second_begin+4)==TextEditorResult::invalid_boundary);
    assert(state->caret()==before);
    assert(view.dispatch(KeyEvent{Key::backspace,true}).handled);
    draw(); assert(state->text()==accent+"Z\nab\n"+flag);
}
}

int main() {
    core_clusters_are_actual_buffer_movement_and_deletion_units();
    layout_wrap_and_hit_cells_never_split_supported_clusters();
    single_line_field_keys_selection_ime_and_pointer_use_graphemes();
    retained_single_line_element_focus_and_selection_notify_the_real_view();
    multiline_editor_normal_scene_keys_and_clipboard_preserve_clusters();
}
