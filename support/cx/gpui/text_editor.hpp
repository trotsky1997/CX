#pragma once

#include "ime.hpp"
#include "scroll.hpp"
#include "text_buffer.hpp"
#include "text_layout.hpp"
#include "widgets.hpp"
#include "text_clipboard.hpp"

#include <cmath>
#include <expected>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace cx::gpui {

enum class TextEditorResult {
    unhandled, handled, changed, invalid_utf8, invalid_boundary, too_large,
    read_only, clipboard_error, ime_error
};
struct TextEditorChanged {
    enum class Kind { edit, selection, scroll, composition, focus, layout, mode };
    Kind kind{};
    bool text_changed{};
    std::size_t anchor{},caret{};
};
using TextEditorClipboard=TextClipboard;
struct TextEditorComposition {
    static constexpr std::string_view action_name="gpui.text-editor.composition";
    enum class Kind { start, update, commit, cancel };
    Kind kind{Kind::update};
    std::string text;
    std::size_t caret{};
    ImeController::Range selection{};
};
struct TextEditorStyle : WidgetStyle {
    TextEditorStyle() {
        foreground={235,239,245,255}; background={24,29,38,255};
        disabled_foreground={135,140,150,255}; disabled_background={35,38,44,255};
        hover_background=background; focus_color={139,188,255,255};
    }
    float line_height{20};
    float cell_width{};
    std::size_t tab_width{4};
    Color selection_color{50,90,150,190};
    Color inactive_selection_color{70,75,88,160};
    Color preedit_color{139,188,255,255};
    bool accept_tab{true};
};

// Owns committed multiline text, selection, undo and preedit. Offsets remain
// UTF-8 byte offsets. Interactive selections use Core's supported grapheme
// boundaries and visual columns use the same TextLayout cell model.
class TextEditorState final : public Widget {
public:
    using Result=TextEditorResult;
    explicit TextEditorState(ViewId id,TextEditorStyle style={},std::size_t max_bytes=1U<<20)
        :Widget(style),id_(id),buffer_(max_bytes),editor_style_(std::move(style)) {
        if(!id_) throw std::invalid_argument("text editor requires a nonzero view ID");
        if(!std::isfinite(style_.font_size) || style_.font_size<=0 ||
           !std::isfinite(style_.padding) || style_.padding<0 ||
           !std::isfinite(editor_style_.line_height) || editor_style_.line_height<=0 ||
           !std::isfinite(editor_style_.cell_width) || editor_style_.cell_width<0 ||
           !editor_style_.tab_width || editor_style_.tab_width>1024)
            throw std::invalid_argument("text editor metrics are invalid");
    }
    TextEditorState(const TextEditorState&)=delete;
    TextEditorState& operator=(const TextEditorState&)=delete;

    [[nodiscard]] ViewId id() const noexcept { return id_; }
    [[nodiscard]] const std::string& text() const noexcept { return buffer_.text(); }
    [[nodiscard]] const TextBuffer& buffer() const noexcept { return buffer_; }
    [[nodiscard]] TextBuffer::Selection selection() const noexcept { return buffer_.selection(); }
    [[nodiscard]] std::size_t anchor() const noexcept { return buffer_.anchor(); }
    [[nodiscard]] std::size_t caret() const noexcept { return buffer_.caret(); }
    [[nodiscard]] std::size_t line_count() const noexcept { return buffer_.line_count(); }
    [[nodiscard]] TextBuffer::LinePosition caret_position() const noexcept {
        return buffer_.byte_to_line_position(caret());
    }
    [[nodiscard]] TextLayout::Position visual_position() const {
        return TextLayout(text(),0,editor_style_.tab_width).byte_to_position(caret());
    }
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }
    // Content protocol version is independent of focus, scroll and selection.
    [[nodiscard]] std::uint64_t document_version() const noexcept { return document_version_; }
    [[nodiscard]] const TextEditorChanged& last_change() const noexcept { return last_change_; }
    [[nodiscard]] const std::string& last_error() const noexcept { return error_; }
    [[nodiscard]] bool read_only() const noexcept { return read_only_; }
    [[nodiscard]] bool composing() const noexcept { return ime_.active(); }
    [[nodiscard]] std::string_view preedit() const noexcept { return ime_.preedit(); }
    [[nodiscard]] Point scroll_offset() const noexcept { return scroll_.offset(); }
    [[nodiscard]] Size viewport_size() const noexcept { return scroll_.viewport_size(); }
    [[nodiscard]] float line_height() const noexcept { return editor_style_.line_height; }

    Result set_text(std::string_view value,TextBuffer::NewlineMode mode=TextBuffer::NewlineMode::normalize_crlf) {
        if(value.size()>buffer_.max_bytes()) return fail(Result::too_large,"editor input byte limit exceeded");
        const auto status=buffer_.set_text(value,mode);
        if(status!=TextBuffer::Status::ok) return translate(status);
        invalidate_ime(); preferred_column_.reset(); refresh_extent(); reveal_caret();
        emit(TextEditorChanged::Kind::edit,true);
        return Result::changed;
    }
    Result set_selection(std::size_t anchor,std::size_t caret) {
        preferred_column_.reset();
        return select_bytes(anchor,caret);
    }
    void set_read_only(bool value) {
        if(read_only_==value) return;
        read_only_=value;
        if(value) invalidate_ime();
        emit(TextEditorChanged::Kind::mode);
    }
    void set_focused(bool value) {
        value=value && enabled_;
        const bool changed=focused_!=value || (!value && ime_.active());
        Widget::set_focused(value);
        if(!value) { dragging_=false; invalidate_ime(); }
        if(changed) emit(TextEditorChanged::Kind::focus);
    }
    void set_enabled(bool value) {
        const bool changed=enabled_!=value;
        if(!value) set_focused(false);
        Widget::set_enabled(value);
        if(changed) emit(TextEditorChanged::Kind::mode);
    }
    void set_clipboard(TextEditorClipboard clipboard) { clipboard_=std::move(clipboard); }
    void on_changed(std::function<void(const TextEditorChanged&)> listener) { observer_=std::move(listener); }
    void on_repaint(std::function<void()> listener) { repaint_=std::move(listener); }

    void layout(Rect bounds) {
        bounds=detail::normalized(bounds);
        const bool resized=bounds_.width!=bounds.width || bounds_.height!=bounds.height;
        Widget::set_bounds(bounds);
        const auto viewport=viewport_bounds();
        scroll_.set_viewport_size({viewport.width,viewport.height});
        refresh_extent();
        if(resized) {
            reveal_caret();
            emit(TextEditorChanged::Kind::layout);
        }
    }
    Result scroll_by(Point delta) {
        const auto before=scroll_.offset();
        scroll_.scroll_by(delta);
        const auto after=scroll_.offset();
        if(before.x==after.x && before.y==after.y) return Result::unhandled;
        emit(TextEditorChanged::Kind::scroll);
        return Result::handled;
    }
    Result scroll_to(Point position) {
        const auto before=scroll_.offset();
        scroll_.set_offset(position);
        const auto after=scroll_.offset();
        if(before.x!=after.x || before.y!=after.y) emit(TextEditorChanged::Kind::scroll);
        return Result::handled;
    }
    Result insert(std::string_view value) {
        if(read_only_) return fail(Result::read_only,"editor is read-only");
        std::string normalized;
        const auto status=normalize_input(value,normalized);
        if(status!=TextBuffer::Status::ok) return translate(status);
        const auto replaced=buffer_.replace_selection(normalized);
        if(replaced!=TextBuffer::Status::ok) return translate(replaced);
        edited();
        return Result::changed;
    }
    Result replace_all(std::string_view value) {
        if(read_only_) return fail(Result::read_only,"editor is read-only");
        std::string normalized;
        const auto status=normalize_input(value,normalized);
        if(status!=TextBuffer::Status::ok) return translate(status);
        const auto old_anchor=anchor(),old_caret=caret();
        (void)buffer_.set_selection(0,text().size());
        const auto result=buffer_.replace_selection(normalized);
        if(result!=TextBuffer::Status::ok) {
            (void)buffer_.set_selection(old_anchor,old_caret);
            return translate(result);
        }
        edited();
        return Result::changed;
    }
    Result replace_range(std::size_t begin,std::size_t end,std::string_view value,
                         std::size_t next_anchor,std::size_t next_caret) {
        if(read_only_) return fail(Result::read_only,"editor is read-only");
        if(composing()) return fail(Result::unhandled,"composition must finish before a document transaction");
        const auto status=buffer_.replace_range(begin,end,value,next_anchor,next_caret);
        if(status!=TextBuffer::Status::ok) return translate(status);
        edited(); return Result::changed;
    }
    Result copy() {
        if(!clipboard_.write) return Result::unhandled;
        const auto selected=selection();
        if(selected.empty()) return Result::handled;
        const std::string owned=text().substr(selected.begin,selected.size());
        const auto copied=clipboard_.write(owned);
        if(!copied) return fail(Result::clipboard_error,copied.error());
        error_.clear(); return Result::handled;
    }
    Result cut() {
        if(read_only_) return fail(Result::read_only,"editor is read-only");
        const auto result=copy();
        if(result!=Result::handled) return result;
        if(buffer_.erase_selection()) { edited(); return Result::changed; }
        return Result::handled;
    }
    Result paste() {
        if(read_only_) return fail(Result::read_only,"editor is read-only");
        if(!clipboard_.read) return Result::unhandled;
        const auto value=clipboard_.read(buffer_.max_bytes());
        if(!value) return fail(Result::clipboard_error,value.error());
        return insert(*value);
    }
    Result undo(bool redo=false) {
        if(read_only_) return fail(Result::read_only,"editor is read-only");
        const bool composing=invalidate_ime();
        if(!(redo?buffer_.redo():buffer_.undo())) {
            if(composing) { refresh_extent(); reveal_caret(); emit(TextEditorChanged::Kind::composition); }
            return Result::handled;
        }
        edited(); return Result::changed;
    }
    Result begin_composition() {
        if(!enabled_ || !focused_ || read_only_) return Result::unhandled;
        if(ime_.begin(buffer_,id_,revision_)!=ImeController::Status::ok)
            return fail(Result::ime_error,"cannot begin editor composition");
        emit(TextEditorChanged::Kind::composition); return Result::handled;
    }
    Result update_composition(std::string_view value,std::size_t cursor,ImeController::Range range={}) {
        if(!enabled_ || !focused_ || read_only_) return Result::unhandled;
        if(!ime_.active()) return fail(Result::ime_error,"editor has no active composition");
        const auto drawing=ime_.drawing();
        if(value.size()>buffer_.max_bytes()-(text().size()-(drawing.replace_end-drawing.replace_begin)))
            return fail(Result::too_large,"editor composition byte limit exceeded");
        if(value.find('\r')!=std::string_view::npos)
            return fail(Result::invalid_utf8,"composition requires LF line endings");
        const auto status=ime_.update(id_,revision_,value,cursor,range);
        if(status==ImeController::Status::invalid_utf8) return fail(Result::invalid_utf8,"invalid composition UTF-8");
        if(status==ImeController::Status::invalid_boundary) return fail(Result::invalid_boundary,"invalid composition byte boundary");
        if(status!=ImeController::Status::ok) return fail(Result::ime_error,"stale editor composition");
        refresh_extent(); reveal_caret(); emit(TextEditorChanged::Kind::composition);
        return Result::handled;
    }
    Result commit_composition() {
        if(!enabled_ || !focused_ || read_only_) return Result::unhandled;
        if(ime_.commit(id_,revision_)!=ImeController::Status::ok)
            return fail(Result::ime_error,"cannot commit editor composition");
        edited(); return Result::changed;
    }
    Result cancel_composition() {
        if(ime_.cancel()!=ImeController::Status::ok) return Result::unhandled;
        refresh_extent(); reveal_caret(); emit(TextEditorChanged::Kind::composition);
        return Result::handled;
    }
    Result handle_composition(const TextEditorComposition& event) {
        switch(event.kind) {
        case TextEditorComposition::Kind::start: return begin_composition();
        case TextEditorComposition::Kind::update: return update_composition(event.text,event.caret,event.selection);
        case TextEditorComposition::Kind::cancel: return cancel_composition();
        case TextEditorComposition::Kind::commit: {
            const bool started=!composing();
            if(started && begin_composition()!=Result::handled) return Result::unhandled;
            const auto updated=update_composition(event.text,event.caret,event.selection);
            if(updated!=Result::handled) {
                const auto message=error_;
                if(started) (void)cancel_composition();
                error_=message;
                return updated;
            }
            return commit_composition();
        }
        }
        return Result::unhandled;
    }

    [[nodiscard]] std::size_t hit_test(Point point) const {
        const auto viewport=viewport_bounds();
        const TextLayout layout(text(),0,editor_style_.tab_width);
        const auto offset=scroll_.offset();
        const auto row_value=std::max(0.0f,(point.y-viewport.y+offset.y)/line_height());
        const auto row=static_cast<std::size_t>(std::min<double>(std::floor(row_value),layout.rows().size()-1));
        const auto column_value=std::max(0.0f,(point.x-viewport.x+offset.x)/cell_width());
        const auto column=static_cast<std::size_t>(std::min<double>(std::floor(column_value+0.5f),layout.rows()[row].cells));
        return layout.position_to_byte(row,column);
    }
    Result handle(const InputEvent& event) {
        if(!enabled_) return Result::unhandled;
        if(const auto* pointer=std::get_if<PointerEvent>(&event)) {
            if(pointer->kind==PointerEvent::Kind::wheel) return scroll_by({pointer->wheel_x,pointer->wheel_y});
            if(pointer->kind==PointerEvent::Kind::cancel) { dragging_=false; return Result::handled; }
            if(pointer->kind==PointerEvent::Kind::down && pointer->button==MouseButton::left) {
                if(!contains(bounds_,pointer->position)) return Result::unhandled;
                set_focused(true); dragging_=true;
                const auto offset=hit_test(pointer->position);
                return set_selection(offset,offset);
            }
            if(pointer->kind==PointerEvent::Kind::up && pointer->button==MouseButton::left) {
                const bool was_dragging=dragging_; dragging_=false;
                return was_dragging?Result::handled:Result::unhandled;
            }
            if(pointer->kind==PointerEvent::Kind::move && dragging_) {
                const auto viewport=viewport_bounds();
                const Point delta{pointer->position.x<viewport.x?pointer->position.x-viewport.x:
                    pointer->position.x>viewport.x+viewport.width?pointer->position.x-viewport.x-viewport.width:0,
                    pointer->position.y<viewport.y?pointer->position.y-viewport.y:
                    pointer->position.y>viewport.y+viewport.height?pointer->position.y-viewport.y-viewport.height:0};
                (void)scroll_by(delta);
                return select_bytes(anchor(),hit_test(pointer->position));
            }
            return Result::unhandled;
        }
        if(!focused_) return Result::unhandled;
        if(const auto* typed=std::get_if<TextEvent>(&event)) return insert(typed->utf8);
        if(const auto* composition=std::get_if<CompositionEvent>(&event)) {
            if(composition->kind==CompositionEvent::Kind::commit && composition->continuation && !composing())
                return Result::unhandled;
            TextEditorComposition value;
            value.text=composition->text; value.caret=composition->caret;
            value.selection={composition->selection_begin,composition->selection_end};
            switch(composition->kind) {
            case CompositionEvent::Kind::start: value.kind=TextEditorComposition::Kind::start; break;
            case CompositionEvent::Kind::update: value.kind=TextEditorComposition::Kind::update; break;
            case CompositionEvent::Kind::commit: value.kind=TextEditorComposition::Kind::commit; break;
            case CompositionEvent::Kind::cancel: value.kind=TextEditorComposition::Kind::cancel; break;
            }
            return handle_composition(value);
        }
        const auto* key=std::get_if<KeyEvent>(&event);
        if(!key || !key->pressed) return Result::unhandled;
        if(composing() && key->modifiers==0 && (key->key==Key::enter || key->key==Key::tab))
            return Result::handled;
        const auto has=[&](Modifier modifier) { return (key->modifiers&static_cast<std::uint8_t>(modifier))!=0; };
        const bool extend=has(Modifier::shift),command=has(Modifier::control)||has(Modifier::super);
        if(has(Modifier::alt)) return Result::unhandled;
        if(command) {
            switch(key->key) {
            case Key::a: return set_selection(0,text().size());
            case Key::c: return copy();
            case Key::x: return cut();
            case Key::v: return paste();
            case Key::z: return undo(extend);
            case Key::home: return move_to(0,extend);
            case Key::end: return move_to(text().size(),extend);
            case Key::left: return horizontal_word(false,extend);
            case Key::right: return horizontal_word(true,extend);
            case Key::backspace: return erase_word(false);
            case Key::delete_key: return erase_word(true);
            default: return Result::unhandled;
            }
        }
        switch(key->key) {
        case Key::left: return horizontal(false,extend);
        case Key::right: return horizontal(true,extend);
        case Key::up: return vertical(-1,extend);
        case Key::down: return vertical(1,extend);
        case Key::home: return line_edge(false,extend);
        case Key::end: return line_edge(true,extend);
        case Key::enter: return insert("\n");
        case Key::tab: return editor_style_.accept_tab && !extend?insert("\t"):Result::unhandled;
        case Key::backspace:
        case Key::delete_key:
            if(read_only_) return fail(Result::read_only,"editor is read-only");
            {
            const bool composing=invalidate_ime();
            if(key->key==Key::backspace?buffer_.backspace():buffer_.erase_forward()) { edited(); return Result::changed; }
            if(composing) { refresh_extent(); reveal_caret(); emit(TextEditorChanged::Kind::composition); }
            return Result::handled;
            }
        case Key::escape: return cancel_composition();
        default: return Result::unhandled;
        }
    }

    [[nodiscard]] bool paint(Scene& scene) const {
        if(!scene.rect({bounds_,fill_color(),style_.corner_radius}) || !scene.push_clip(viewport_bounds())) return false;
        const auto display=display_state();
        const TextLayout layout(display.text,0,editor_style_.tab_width);
        const auto viewport=viewport_bounds();
        const auto scroll=scroll_.offset();
        const auto first=std::min(layout.rows().size(),static_cast<std::size_t>(std::floor(scroll.y/line_height())));
        const auto last=std::min<double>(layout.rows().size(),std::ceil((scroll.y+viewport.height)/line_height()));
        bool ok=true;
        for(auto row=first;row<static_cast<std::size_t>(last) && ok;++row) {
            const auto& line=layout.rows()[row];
            const float y=viewport.y+static_cast<float>(row)*line_height()-scroll.y;
            if(!display.selection.empty()) ok=paint_range(scene,layout,row,display.selection.begin,
                display.selection.end,y,focused_?editor_style_.selection_color:editor_style_.inactive_selection_color,false);
            if(ok) ok=scene.text({{viewport.x-scroll.x,y},expanded_line(display.text,line),text_color(),style_.font_size});
            if(ok && ime_.active()) ok=paint_range(scene,layout,row,display.preedit_begin,display.preedit_end,
                y,editor_style_.preedit_color,true);
        }
        if(ok && focused_ && enabled_) {
            const auto caret=layout.byte_to_position(display.caret);
            ok=scene.rect({{viewport.x+static_cast<float>(caret.column)*cell_width()-scroll.x,
                           viewport.y+static_cast<float>(caret.row)*line_height()-scroll.y,
                           1,line_height()},style_.focus_color,0});
        }
        const bool popped=scene.pop_clip();
        return ok && popped;
    }
    void draw(Scene& scene) const override { (void)paint(scene); }

private:
    struct Display {
        std::string text;
        TextBuffer::Selection selection;
        std::size_t caret{},preedit_begin{},preedit_end{};
    };
    Display display_state() const {
        Display out{text(),selection(),caret()};
        if(ime_.active()) {
            const auto composition=ime_.drawing();
            out.text.replace(composition.replace_begin,composition.replace_end-composition.replace_begin,composition.text);
            out.selection={composition.replace_begin+composition.selection.begin,composition.replace_begin+composition.selection.end};
            out.caret=composition.replace_begin+composition.caret;
            out.preedit_begin=composition.replace_begin; out.preedit_end=composition.replace_begin+composition.text.size();
        }
        return out;
    }
    [[nodiscard]] float cell_width() const noexcept {
        return editor_style_.cell_width>0?editor_style_.cell_width:std::max(1.0f,style_.font_size*0.6f);
    }
    [[nodiscard]] Rect viewport_bounds() const noexcept {
        return {bounds_.x+style_.padding,bounds_.y+style_.padding,
                std::max(0.0f,bounds_.width-2*style_.padding),std::max(0.0f,bounds_.height-2*style_.padding)};
    }
    void refresh_extent() {
        const auto display=display_state();
        const TextLayout layout(display.text,0,editor_style_.tab_width);
        std::size_t columns=0;
        for(const auto& row:layout.rows()) columns=std::max(columns,row.cells);
        scroll_.set_content_size({static_cast<float>(columns)*cell_width()+1,
                                 static_cast<float>(layout.rows().size())*line_height()});
    }
    void reveal_caret() {
        const auto display=display_state();
        const auto point=TextLayout(display.text,0,editor_style_.tab_width).byte_to_position(display.caret);
        scroll_.ensure_visible({static_cast<float>(point.column)*cell_width(),
                                static_cast<float>(point.row)*line_height(),1,line_height()});
    }
    Result select_bytes(std::size_t anchor,std::size_t caret) {
        const auto before_anchor=buffer_.anchor(),before_caret=buffer_.caret();
        const auto before_scroll=scroll_.offset();
        const bool composing=ime_.active();
        const auto status=buffer_.set_grapheme_selection(anchor,caret);
        if(status!=TextBuffer::Status::ok) return translate(status);
        invalidate_ime(); refresh_extent(); reveal_caret();
        const auto after_scroll=scroll_.offset();
        if(before_anchor!=anchor || before_caret!=caret || composing ||
           before_scroll.x!=after_scroll.x || before_scroll.y!=after_scroll.y)
            emit(TextEditorChanged::Kind::selection);
        return Result::handled;
    }
    Result move_to(std::size_t offset,bool extend) {
        preferred_column_.reset();
        return select_bytes(extend?anchor():offset,offset);
    }
    Result horizontal(bool right,bool extend) {
        auto offset=caret();
        const auto selected=selection();
        if(!extend && !selected.empty()) offset=right?selected.end:selected.begin;
        else if(right) offset=buffer_.next_grapheme(offset);
        else offset=buffer_.previous_grapheme(offset);
        return move_to(offset,extend);
    }
    enum class WordClass { whitespace, word, punctuation };
    static WordClass word_class(unsigned char byte) noexcept {
        if(byte==' ' || byte=='\t' || byte=='\n' || byte=='\r' || byte=='\f' || byte=='\v')
            return WordClass::whitespace;
        if(byte>=0x80 || (byte>='a' && byte<='z') || (byte>='A' && byte<='Z') ||
           (byte>='0' && byte<='9') || byte=='_') return WordClass::word;
        return WordClass::punctuation;
    }
    // Navigation uses grapheme boundaries with ASCII word/punctuation classes.
    // Non-ASCII graphemes join a word run and whitespace separates runs.
    std::size_t word_boundary(std::size_t offset,bool right) const noexcept {
        const GraphemeText graphemes(text());
        if(right) {
            if(offset==text().size()) return offset;
            const auto first=word_class(static_cast<unsigned char>(text()[offset]));
            if(first!=WordClass::whitespace) {
                while(offset<text().size() && word_class(static_cast<unsigned char>(text()[offset]))==first)
                    offset=graphemes.at_boundary(offset).end;
            }
            while(offset<text().size() && word_class(static_cast<unsigned char>(text()[offset]))==WordClass::whitespace)
                offset=graphemes.at_boundary(offset).end;
            return offset;
        }
        std::size_t previous_start=0,run_start=0;
        WordClass previous=WordClass::whitespace;
        for(std::size_t at=0;at<offset;) {
            const auto kind=word_class(static_cast<unsigned char>(text()[at]));
            if(at==0 || kind!=previous) run_start=at;
            if(kind!=WordClass::whitespace) previous_start=run_start;
            previous=kind;
            at=graphemes.at_boundary(at).end;
        }
        return previous_start;
    }
    Result horizontal_word(bool right,bool extend) {
        const auto selected=selection();
        const auto offset=!extend && !selected.empty()
            ? (right?selected.end:selected.begin) : word_boundary(caret(),right);
        return move_to(offset,extend);
    }
    Result erase_word(bool right) {
        if(read_only_) return fail(Result::read_only,"editor is read-only");
        const bool composing=invalidate_ime();
        const auto selected=selection();
        const auto boundary=selected.empty()?word_boundary(caret(),right):caret();
        const auto begin=selected.empty()?std::min(caret(),boundary):selected.begin;
        const auto end=selected.empty()?std::max(caret(),boundary):selected.end;
        if(begin==end) {
            if(composing) { refresh_extent(); reveal_caret(); emit(TextEditorChanged::Kind::composition); }
            return Result::handled;
        }
        const auto status=buffer_.replace_range(begin,end,{},begin,begin);
        if(status!=TextBuffer::Status::ok) return translate(status);
        edited();
        return Result::changed;
    }
    Result vertical(int delta,bool extend) {
        const TextLayout layout(text(),0,editor_style_.tab_width);
        const auto point=layout.byte_to_position(caret());
        if(!preferred_column_) preferred_column_=point.column;
        const auto row=delta<0?(point.row?point.row-1:0):std::min(point.row+1,layout.rows().size()-1);
        const auto offset=layout.position_to_byte(row,*preferred_column_);
        return select_bytes(extend?anchor():offset,offset);
    }
    Result line_edge(bool end,bool extend) {
        const TextLayout layout(text(),0,editor_style_.tab_width);
        const auto& line=layout.rows()[layout.byte_to_position(caret()).row];
        return move_to(end?line.byte_end:line.byte_begin,extend);
    }
    TextBuffer::Status normalize_input(std::string_view value,std::string& normalized) const {
        if(value.size()>buffer_.max_bytes()) return TextBuffer::Status::too_large;
        TextBuffer input(buffer_.max_bytes(),0,0);
        const auto status=input.set_text(value,TextBuffer::NewlineMode::normalize_crlf);
        if(status==TextBuffer::Status::ok) normalized=input.text();
        return status;
    }
    Result translate(TextBuffer::Status status) {
        switch(status) {
        case TextBuffer::Status::ok: return Result::handled;
        case TextBuffer::Status::invalid_utf8: return fail(Result::invalid_utf8,"editor requires valid UTF-8 and LF/CRLF text");
        case TextBuffer::Status::invalid_boundary: return fail(Result::invalid_boundary,"selection is not a supported grapheme boundary");
        case TextBuffer::Status::too_large: return fail(Result::too_large,"editor byte limit exceeded");
        }
        return Result::unhandled;
    }
    Result fail(Result result,std::string message) { error_=std::move(message); return result; }
    bool invalidate_ime() {
        const bool active=ime_.active();
        if(++revision_==0) ++revision_;
        if(ime_.active()) (void)ime_.cancel();
        return active;
    }
    void edited() {
        buffer_.align_grapheme_selection();
        invalidate_ime(); preferred_column_.reset(); refresh_extent(); reveal_caret();
        emit(TextEditorChanged::Kind::edit,true);
    }
    void emit(TextEditorChanged::Kind kind,bool text_changed=false) {
        error_.clear();
        if(++generation_==0) ++generation_;
        if(text_changed && ++document_version_==0) ++document_version_;
        last_change_={kind,text_changed,anchor(),caret()};
        const auto listener=observer_; const auto repaint=repaint_;
        if(listener) listener(last_change_);
        if(repaint) repaint();
    }
    static bool continuation(char value) noexcept { return (static_cast<unsigned char>(value)&0xc0)==0x80; }
    std::string expanded_line(const std::string& text,const TextLayout::Row& row) const {
        std::string result; std::size_t column=0;
        const GraphemeText graphemes(text);
        for(auto offset=row.byte_begin;offset<row.byte_end;) {
            if(text[offset]=='\t') {
                const auto count=editor_style_.tab_width-column%editor_style_.tab_width;
                result.append(count,' '); column+=count; ++offset;
            } else {
                const auto cluster=graphemes.at_boundary(offset);
                result.append(text,offset,cluster.end-offset); offset=cluster.end; column+=cluster.cells;
            }
        }
        return result;
    }
    bool paint_range(Scene& scene,const TextLayout& layout,std::size_t index,std::size_t begin,
                     std::size_t end,float y,Color color,bool underline) const {
        const auto& row=layout.rows()[index];
        if(begin>row.byte_end || end<=row.byte_begin) return true;
        const auto left=layout.byte_to_position(std::max(begin,row.byte_begin)).column;
        auto right=layout.byte_to_position(std::min(end,row.byte_end)).column;
        if(row.hard_break && end>row.byte_end) right=std::max(right,row.cells+1);
        if(right<=left) return true;
        const auto viewport=viewport_bounds();
        return scene.rect({{viewport.x+static_cast<float>(left)*cell_width()-scroll_.offset().x,
            underline?y+line_height()-2:y,static_cast<float>(right-left)*cell_width(),
            underline?1.0f:line_height()},color,0});
    }

    ViewId id_;
    TextBuffer buffer_;
    ImeController ime_;
    ScrollViewport scroll_;
    TextEditorStyle editor_style_;
    TextEditorClipboard clipboard_;
    std::function<void(const TextEditorChanged&)> observer_;
    std::function<void()> repaint_;
    TextEditorChanged last_change_{};
    std::optional<std::size_t> preferred_column_;
    std::uint64_t revision_{1},generation_{1},document_version_{1};
    bool read_only_{},dragging_{};
    std::string error_;
};

} // namespace cx::gpui
