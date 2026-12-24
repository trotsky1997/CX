#pragma once

#include "text_editor_element.hpp"
#include "text_field.hpp"

namespace cx::gpui {

struct FindOpen {
    static constexpr std::string_view action_name="gpui.text-find.open";
    bool use_selection{true};
};
struct FindClose { static constexpr std::string_view action_name="gpui.text-find.close"; };
struct FindNext {
    static constexpr std::string_view action_name="gpui.text-find.next";
    bool reverse{};
};
struct FindSetQuery {
    static constexpr std::string_view action_name="gpui.text-find.query";
    std::string text;
};
struct TextFindMatch { std::size_t begin{},end{}; };
struct TextFindChanged {
    enum class Kind { open,close,query,match,options,source,editor,error,focus };
    enum class Focus { none,query,editor };
    Kind kind{};
    Focus focus{Focus::none};
    std::optional<std::size_t> current;
    std::size_t count{};
    bool truncated{},text_changed{};
    std::string error;
};
[[nodiscard]] inline std::string text_find_query_id(std::string_view key) { return std::string(key)+"/query"; }
[[nodiscard]] inline WidgetStyle text_find_style() {
    WidgetStyle style;
    style.foreground=rgb(0xeef3fa); style.background=rgb(0x1a2534); style.hover_background=style.background;
    style.disabled_foreground=rgb(0x94a3b8); style.disabled_background=style.background;
    style.focus_color=rgb(0x8bbcff); style.padding=5;
    return style;
}

// Literal UTF-8 search over an owned editor. ASCII case folding is explicit;
// original match byte ranges are retained, and visible selection expands to
// Core's supported grapheme boundaries without modifying document bytes.
class TextEditorFindState {
public:
    TextEditorFindState(std::shared_ptr<TextEditorState> editor,ViewId query_id,
                        std::size_t maximum_matches=4096,std::size_t query_bytes=256)
        :editor_(std::move(editor)),field_(query_id,text_find_style(),query_bytes),
         limit_(maximum_matches),query_bytes_(query_bytes) {
        if(!editor_ || !query_id || !limit_ || limit_>65536 || !query_bytes_ || query_bytes_>4096)
            throw std::invalid_argument("find requires an owned editor and bounded query/match state");
    }
    [[nodiscard]] const std::shared_ptr<TextEditorState>& editor() const noexcept { return editor_; }
    [[nodiscard]] TextField& field() noexcept { return field_; }
    [[nodiscard]] const std::string& query() const noexcept { return query_; }
    [[nodiscard]] bool is_open() const noexcept { return open_; }
    [[nodiscard]] bool match_case() const noexcept { return match_case_; }
    [[nodiscard]] bool wrap() const noexcept { return wrap_; }
    [[nodiscard]] bool truncated() const noexcept { return truncated_; }
    [[nodiscard]] const std::vector<TextFindMatch>& matches() const noexcept { return matches_; }
    [[nodiscard]] std::optional<std::size_t> current() const noexcept { return current_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const TextFindChanged& last_change() const noexcept { return event_; }
    [[nodiscard]] std::string status() const {
        if(query_.empty()) return "Find in document";
        std::string value=matches_.empty()?"No matches":current_?
            std::to_string(*current_+1)+" / "+std::to_string(matches_.size())+(truncated_?"+":"")+" matches":
            std::to_string(matches_.size())+(truncated_?"+":"")+" matches";
        if(!error_.empty()) value+=" - "+error_;
        return value;
    }
    bool open(bool use_selection=true) {
        const bool was_open=open_; open_=true; error_.clear(); field_.set_focused(true);
        if(!was_open && use_selection) {
            const auto selected=editor_->selection();
            if(!selected.empty() && selected.size()<=query_bytes_) {
                const auto text=editor_->text().substr(selected.begin,selected.size());
                if(text.find_first_of("\r\n")==std::string::npos) (void)set_query(text);
            }
        }
        rebuild(true);
        (void)field_.set_selection(0,field_.text().size());
        emit(TextFindChanged::Kind::open,TextFindChanged::Focus::query);
        return true;
    }
    bool close() {
        if(!open_) return false;
        open_=false; field_.set_focused(false); error_.clear();
        emit(TextFindChanged::Kind::close,TextFindChanged::Focus::editor); return true;
    }
    bool set_query(std::string_view value) {
        if(field_.text()!=value && field_.set_text(value)!=TextField::Result::changed)
            return reject("Query requires a bounded single UTF-8 line");
        if(query_==value) return true;
        query_.assign(value); error_.clear(); rebuild(true);
        emit(TextFindChanged::Kind::query,TextFindChanged::Focus::query); return true;
    }
    bool set_match_case(bool enabled) {
        if(match_case_==enabled) return true;
        match_case_=enabled; error_.clear(); rebuild(true);
        emit(TextFindChanged::Kind::options); return true;
    }
    bool set_wrap(bool enabled) {
        if(wrap_==enabled) return true;
        wrap_=enabled; error_.clear();
        emit(TextFindChanged::Kind::options); return true;
    }
    bool refresh() {
        if(!open_ || source_==editor_->text()) return false;
        rebuild(false); emit(TextFindChanged::Kind::source,TextFindChanged::Focus::none,true); return true;
    }
    bool step(bool reverse=false,TextFindChanged::Focus focus=TextFindChanged::Focus::query) {
        (void)refresh(); error_.clear();
        if(matches_.empty()) { emit(TextFindChanged::Kind::match,focus); return false; }
        std::optional<std::size_t> selected;
        if(current_) {
            if(reverse) {
                if(*current_) selected=*current_-1;
                else if(wrap_) selected=matches_.size()-1;
            } else {
                if(*current_+1<matches_.size()) selected=*current_+1;
                else if(wrap_) selected=0;
            }
        } else {
            const auto caret=editor_->caret();
            if(reverse) {
                for(std::size_t index=matches_.size();index>0;--index)
                    if(matches_[index-1].end<=caret) { selected=index-1; break; }
                if(!selected && wrap_) selected=matches_.size()-1;
            } else {
                for(std::size_t index=0;index<matches_.size();++index)
                    if(matches_[index].begin>=caret) { selected=index; break; }
                if(!selected && wrap_) selected=0;
            }
        }
        if(!selected) {
            error_=reverse?"Start of matches":"End of matches";
            emit(TextFindChanged::Kind::match,focus); return false;
        }
        reveal(*selected); emit(TextFindChanged::Kind::match,focus); return true;
    }
    void editor_changed(const TextEditorChanged& changed) {
        if(changed.text_changed) (void)refresh();
        if(current_) {
            const GraphemeText graphemes(editor_->text());
            const auto match=matches_[*current_];
            const auto selection=editor_->selection();
            if(selection.begin!=graphemes.floor(match.begin) || selection.end!=graphemes.ceil(match.end))
                current_.reset();
        }
        emit(TextFindChanged::Kind::editor,TextFindChanged::Focus::none,changed.text_changed);
    }
    void interaction() { emit(TextFindChanged::Kind::focus); }
    bool reject(std::string message) {
        error_=std::move(message); emit(TextFindChanged::Kind::error,TextFindChanged::Focus::query); return false;
    }
    void on_changed(std::function<void(const TextFindChanged&)> listener) { listener_=std::move(listener); }
    void on_repaint(std::function<void()> listener) { repaint_=std::move(listener); }
private:
    static std::string folded(std::string value) {
        for(auto& byte:value) if(byte>='A' && byte<='Z') byte=static_cast<char>(byte-'A'+'a');
        return value;
    }
    void rebuild(bool select) {
        source_=editor_->text(); matches_.clear(); current_.reset(); truncated_=false;
        if(query_.empty()) return;
        const auto haystack=match_case_?source_:folded(source_);
        const auto needle=match_case_?query_:folded(query_);
        for(std::size_t offset=0;offset<=haystack.size();) {
            const auto found=haystack.find(needle,offset);
            if(found==std::string::npos) break;
            if(matches_.size()==limit_) { truncated_=true; break; }
            matches_.push_back({found,found+needle.size()}); offset=found+needle.size();
        }
        if(select) {
            const auto anchor=editor_->selection().begin;
            for(std::size_t index=0;index<matches_.size();++index)
                if(matches_[index].begin>=anchor) { reveal(index); break; }
            if(!current_ && wrap_ && !matches_.empty()) reveal(0);
        } else {
            const auto selected=editor_->selection();
            for(std::size_t index=0;index<matches_.size();++index)
                if(matches_[index].begin==selected.begin && matches_[index].end==selected.end) { current_=index; break; }
        }
    }
    void reveal(std::size_t index) {
        const GraphemeText graphemes(editor_->text());
        const auto match=matches_[index];
        (void)editor_->set_selection(graphemes.floor(match.begin),graphemes.ceil(match.end));
        current_=index;
    }
    void emit(TextFindChanged::Kind kind,TextFindChanged::Focus focus=TextFindChanged::Focus::none,bool text_changed=false) {
        if(++revision_==0) ++revision_;
        event_={kind,focus,current_,matches_.size(),truncated_,text_changed,error_};
        const auto event=event_; const auto listener=listener_; const auto repaint=repaint_;
        if(listener) listener(event);
        if(repaint) repaint();
    }
    std::shared_ptr<TextEditorState> editor_;
    TextField field_;
    std::string query_,source_,error_;
    std::vector<TextFindMatch> matches_;
    std::size_t limit_,query_bytes_;
    std::optional<std::size_t> current_;
    bool open_{},match_case_{},wrap_{true},truncated_{};
    std::uint64_t revision_{1};
    TextFindChanged event_;
    std::function<void(const TextFindChanged&)> listener_;
    std::function<void()> repaint_;
};

class FindBarElement : public Styled<FindBarElement> {
public:
    using ChangeListener=std::function<void(const TextFindChanged&,EventContext&)>;
    FindBarElement(std::string key,std::shared_ptr<TextEditorFindState> state):key_(std::move(key)),state_(std::move(state)) {
        if(key_.empty() || !state_) throw std::invalid_argument("find bar requires a key and owned state");
        style_.width=percent(100); style_.height=cx::gpui::px(62);
    }
    FindBarElement& on_changed(ChangeListener listener) { listener_=std::move(listener); return *this; }
    [[nodiscard]] Element render() const {
        const auto state=state_; const auto listener=listener_;
        const auto operate=[state,listener](auto function,EventContext& route) {
            const auto revision=state->revision(); const bool result=function();
            if(revision!=state->revision() && listener) listener(state->last_change(),route);
            return result;
        };
        auto root=div().id(key_).style(style_).flex_col().p(4).gap(4).bg(rgb(0x263447)).text_color(rgb(0xeaf0f8));
        if(!state->is_open()) { root.display(false); return root; }
        auto controls=div().id(key_+"/controls").w_full().h(30).shrink(0).flex_row().gap(4);
        auto query=Element::custom([](Size size) { return Size{size.width,30}; },
            [state](Scene& scene,Rect bounds) { state->field().layout(bounds); return state->field().paint(scene); });
        query.id(text_find_query_id(key_)).w(0).grow().h_full().focusable().pointer_capture().key_context("TextFindQuery");
        query.on_focus([state,operate](const FocusEvent& focus,EventContext& route) {
            const auto previous=state->field().focused(); state->field().set_focused(focus.focused);
            if(previous!=state->field().focused()) (void)operate([&] { state->interaction(); return true; },route);
        });
        query.on_input([state,operate](const InputEvent& event,EventContext& route) {
            if(const auto* key=std::get_if<KeyEvent>(&event);key && key->pressed) {
                const auto shift=static_cast<std::uint8_t>(Modifier::shift);
                if(state->field().composing() && key->key==Key::enter) {
                    route.prevent_default(); route.stop_propagation(); return;
                }
                if(!state->field().composing() && key->key==Key::enter && (key->modifiers==0 || key->modifiers==shift)) {
                    (void)operate([&] { return state->step(key->modifiers==shift); },route);
                    route.prevent_default(); route.stop_propagation(); return;
                }
                if(!state->field().composing() && key->key==Key::escape && key->modifiers==0) {
                    (void)operate([&] { return state->close(); },route);
                    route.prevent_default(); route.stop_propagation(); return;
                }
            }
            const auto anchor=state->field().anchor(),caret=state->field().caret();
            const auto result=state->field().handle(event);
            if(result==TextField::Result::changed) (void)operate([&] { return state->set_query(state->field().text()); },route);
            else if(anchor!=state->field().anchor() || caret!=state->field().caret() ||
                    (std::holds_alternative<CompositionEvent>(event) && result==TextField::Result::handled))
                (void)operate([&] { state->interaction(); return true; },route);
            else if(result!=TextField::Result::handled && result!=TextField::Result::unhandled)
                (void)operate([&] { return state->reject(result==TextField::Result::clipboard_error?
                    state->field().last_error():"Query requires a bounded single UTF-8 line"); },route);
            if(result!=TextField::Result::unhandled) {
                if(!std::holds_alternative<PointerEvent>(event)) route.prevent_default();
                route.stop_propagation();
            }
        });
        controls.child(std::move(query));
        const auto button=[&](std::string suffix,std::string label,float width,auto action,bool checked=false) {
            auto element=div().id(key_+"/"+suffix).w(width).h_full().shrink(0).flex_row().items_center().justify_center()
                .bg(checked?rgb(0x42658f):rgb(0x34475f)).border(1,Color{0,0,0,0})
                .focused_style(PaintStyle{}.border_color(rgb(0x8bbcff)))
                .child(text(std::move(label)).id(key_+"/"+suffix+"/label"));
            element.on_click([operate,action](const ClickEvent& click,EventContext& route) {
                if(click.button==MouseButton::left) {
                    (void)operate(action,route); route.prevent_default(); route.stop_propagation();
                }
            });
            return element;
        };
        controls.child(button("previous","<",28,[state] { return state->step(true); }).enabled(!state->matches().empty()));
        controls.child(button("next",">",28,[state] { return state->step(); }).enabled(!state->matches().empty()));
        controls.child(button("case","Aa",36,[state] { return state->set_match_case(!state->match_case()); },state->match_case()));
        controls.child(button("wrap","Wrap",48,[state] { return state->set_wrap(!state->wrap()); },state->wrap()));
        controls.child(button("close","x",28,[state] { return state->close(); }));
        root.child(std::move(controls)).child(text(state->status()).id(key_+"/status").h(18).shrink(0).text_size(12));
        root.on_action<FindSetQuery>([state,operate](const FindSetQuery& action,EventContext& route) {
            (void)operate([&] { return state->set_query(action.text); },route);
        });
        root.on_action<FindNext>([state,operate](const FindNext& action,EventContext& route) {
            (void)operate([&] { return state->step(action.reverse); },route);
        });
        root.on_action<FindClose>([state,operate](const FindClose&,EventContext& route) {
            (void)operate([&] { return state->close(); },route);
        });
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        if(!base || base>std::numeric_limits<std::uint64_t>::max()-13) throw std::invalid_argument("find AX IDs unavailable");
        std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
        const auto add=[&](std::string key,std::uint64_t id,AccessibilityRole role,std::string label,bool focusable=false,bool checked=false) {
            ElementAccessibilityMetadata item;
            item.id=id; item.role=role; item.label=std::move(label); item.focusable=focusable; item.checked=checked;
            metadata.emplace(std::move(key),std::move(item));
        };
        add(key_,base,AccessibilityRole::Group,"Find in document");
        add(key_+"/controls",base+1,AccessibilityRole::Group,"Find controls");
        add(text_find_query_id(key_),base+2,AccessibilityRole::TextInput,"Find text",true);
        metadata.at(text_find_query_id(key_)).value=state_->query();
        metadata.at(text_find_query_id(key_)).value_action=std::string(FindSetQuery::action_name);
        const char* suffixes[]={"previous","next","case","wrap","close"};
        const char* labels[]={"Previous match","Next match","Match ASCII case","Wrap matches","Close find"};
        for(std::size_t index=0;index<5;++index) {
            const bool checked=index==2?state_->match_case():index==3?state_->wrap():false;
            add(key_+"/"+suffixes[index],base+3+index*2,index==2 || index==3?AccessibilityRole::Checkbox:AccessibilityRole::Button,
                labels[index],true,checked);
            add(key_+"/"+suffixes[index]+"/label",base+4+index*2,AccessibilityRole::Label,labels[index]);
        }
        add(key_+"/status",base+13,AccessibilityRole::Label,state_->status());
        return [metadata=std::move(metadata)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
            const auto found=metadata.find(element.id());
            return found==metadata.end()?std::nullopt:std::optional<ElementAccessibilityMetadata>{found->second};
        };
    }
private:
    std::string key_;
    std::shared_ptr<TextEditorFindState> state_;
    ChangeListener listener_;
};

[[nodiscard]] inline std::optional<Action> text_find_accessibility_action(std::string_view name,const AccessibilityAction& request) {
    const auto* value=std::get_if<AccessibilityValueChange>(&request);
    return name==FindSetQuery::action_name && value?std::optional<Action>{Action::of(FindSetQuery{value->value})}:std::nullopt;
}

class SearchableTextEditorElement : public Styled<SearchableTextEditorElement> {
public:
    using ChangeListener=std::function<void(const TextFindChanged&,EventContext&)>;
    SearchableTextEditorElement(std::string key,std::shared_ptr<TextEditorFindState> state,
                                std::string editor_key={},std::string label="Text editor")
        :key_(std::move(key)),editor_key_(editor_key.empty()?key_+"/editor":std::move(editor_key)),
         label_(std::move(label)),state_(std::move(state)) {
        if(key_.empty() || !state_) throw std::invalid_argument("searchable editor requires a key and owned find state");
        style_.width=percent(100); style_.height=percent(100);
    }
    SearchableTextEditorElement& on_changed(ChangeListener listener) { listener_=std::move(listener); return *this; }
    SearchableTextEditorElement& on_error(TextEditorElement::ErrorListener listener) { error_=std::move(listener); return *this; }
    [[nodiscard]] Element render() const {
        (void)state_->refresh();
        const auto state=state_; const auto listener=listener_;
        auto root=div().id(key_).style(style_).flex_col().key_context("TextEditorFind");
        auto bar=FindBarElement(key_+"/find",state);
        bar.on_changed(listener); root.child(bar.render().shrink(0));
        auto editor=TextEditorElement(editor_key_,state->editor(),label_);
        editor.on_error(error_);
        editor.h(0).grow().on_changed([state,listener](const TextEditorChanged& event,EventContext& route) {
            state->editor_changed(event);
            if(listener) listener(state->last_change(),route);
        });
        root.child(editor.render());
        root.on_action<FindOpen>([state,listener](const FindOpen& action,EventContext& route) {
            (void)state->open(action.use_selection);
            if(listener) listener(state->last_change(),route);
        });
        root.on_action<FindClose>([state,listener](const FindClose&,EventContext& route) {
            if(!state->close()) { route.propagate(); return; }
            if(listener) listener(state->last_change(),route);
        });
        root.on_action<FindNext>([state,listener](const FindNext& action,EventContext& route) {
            if(!state->is_open()) (void)state->open(false);
            else (void)state->step(action.reverse,TextFindChanged::Focus::editor);
            if(listener) listener(state->last_change(),route);
        });
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        if(!base || base>std::numeric_limits<std::uint64_t>::max()-18) throw std::invalid_argument("editor find AX IDs unavailable");
        auto bar=FindBarElement(key_+"/find",state_).accessibility(base+1);
        auto editor=TextEditorElement(editor_key_,state_->editor(),label_).accessibility(base+17);
        return [key=key_,base,bar=std::move(bar),editor=std::move(editor)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
            if(element.id()==key) { ElementAccessibilityMetadata item; item.id=base; item.role=AccessibilityRole::Group; item.label="Searchable editor"; return item; }
            if(auto item=bar(element)) return item;
            return editor(element);
        };
    }
    [[nodiscard]] std::string focus_target(const TextFindChanged& event) const {
        if(event.focus==TextFindChanged::Focus::query) return text_find_query_id(key_+"/find");
        if(event.focus==TextFindChanged::Focus::editor) return text_editor_input_id(editor_key_);
        return {};
    }
private:
    std::string key_,editor_key_,label_;
    std::shared_ptr<TextEditorFindState> state_;
    ChangeListener listener_;
    TextEditorElement::ErrorListener error_;
};

class SearchableTextEditorView {
public:
    SearchableTextEditorView(std::string key,std::shared_ptr<TextEditorFindState> state):key_(std::move(key)),state_(std::move(state)) {
        (void)SearchableTextEditorElement(key_,state_);
    }
    [[nodiscard]] const std::shared_ptr<TextEditorFindState>& state() const noexcept { return state_; }
    [[nodiscard]] Element render(Context<SearchableTextEditorView>& cx) {
        auto editor=SearchableTextEditorElement(key_,state_);
        editor.on_changed(cx.listener([](SearchableTextEditorView& self,const TextFindChanged& event,Context<SearchableTextEditorView>& cx) {
            const auto target=SearchableTextEditorElement(self.key_,self.state_).focus_target(event);
            if(!target.empty()) cx.request_focus(target);
            cx.notify();
        }));
        return editor.render();
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        return SearchableTextEditorElement(key_,state_).accessibility(base);
    }
private:
    std::string key_;
    std::shared_ptr<TextEditorFindState> state_;
};

} // namespace cx::gpui
