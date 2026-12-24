#pragma once

#include "text_find_element.hpp"

#include <charconv>

namespace cx::gpui {

struct GoToLineOpen { static constexpr std::string_view action_name="gpui.editor.go-to-line.open"; };
struct GoToLineClose { static constexpr std::string_view action_name="gpui.editor.go-to-line.close"; };
struct GoToLineSubmit { static constexpr std::string_view action_name="gpui.editor.go-to-line.submit"; };
struct GoToLineSetQuery {
    static constexpr std::string_view action_name="gpui.editor.go-to-line.query";
    std::string text;
};
struct EditorGoToLine {
    static constexpr std::string_view action_name="gpui.editor.go-to-line";
    std::size_t line{1},column{1};
    bool extend{};
};
struct TextNavigationChanged {
    enum class Focus { none,query,editor };
    Focus focus{Focus::none};
    bool open{},navigated{};
    std::string error;
};
[[nodiscard]] inline std::string go_to_line_query_id(std::string_view key) { return std::string(key)+"/query"; }

// One-based line and supported grapheme column. The end-of-line caret is a
// valid extra column; tabs and emoji clusters each count as one column here.
class TextEditorGoToLineState {
public:
    TextEditorGoToLineState(std::shared_ptr<TextEditorState> editor,ViewId query_id)
        :editor_(std::move(editor)),field_(query_id,text_find_style(),64) {
        if(!editor_ || !query_id) throw std::invalid_argument("line navigation requires an editor and query identity");
    }
    [[nodiscard]] const std::shared_ptr<TextEditorState>& editor() const noexcept { return editor_; }
    [[nodiscard]] TextField& field() noexcept { return field_; }
    [[nodiscard]] const std::string& query() const noexcept { return field_.text(); }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] bool is_open() const noexcept { return open_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const TextNavigationChanged& last_change() const noexcept { return event_; }
    [[nodiscard]] std::string status() const {
        return error_.empty()?"Line[:column], 1.."+std::to_string(editor_->line_count()):error_;
    }
    bool open() {
        open_=true; error_.clear();
        (void)field_.set_text(std::to_string(editor_->caret_position().line+1));
        (void)field_.set_selection(0,field_.text().size());
        field_.set_focused(true); emit(TextNavigationChanged::Focus::query); return true;
    }
    bool close() {
        if(!open_) return false;
        open_=false; error_.clear(); field_.set_focused(false);
        emit(TextNavigationChanged::Focus::editor); return true;
    }
    bool set_query(std::string_view query) {
        if(field_.text()!=query && field_.set_text(query)!=TextField::Result::changed)
            return reject("Use a single UTF-8 line of at most 64 bytes");
        edited(); return true;
    }
    void edited() { error_.clear(); emit(); }
    void interaction() { emit(); }
    bool submit() {
        auto query=trim(field_.text());
        const auto colon=query.find(':');
        std::size_t line{},column=1;
        if(!number(trim(query.substr(0,colon)),line) ||
           (colon!=std::string_view::npos && !number(trim(query.substr(colon+1)),column)))
            return reject("Enter a positive line or line:column");
        return go(line,column);
    }
    bool go(std::size_t line,std::size_t column=1,bool extend=false) {
        if(!line || line>editor_->line_count()) return reject("Line is outside the loaded text");
        if(!column) return reject("Column starts at 1");
        const auto& source=editor_->text();
        const auto begin=editor_->buffer().line_start(line-1);
        auto end=source.find('\n',begin); if(end==std::string::npos) end=source.size();
        const auto row=std::string_view(source).substr(begin,end-begin);
        const GraphemeText graphemes(row);
        std::size_t byte=0;
        for(std::size_t current=1;current<column;++current) {
            if(byte==row.size()) return reject("Column is outside the selected line");
            byte=graphemes.at_boundary(byte).end;
        }
        const auto offset=begin+byte;
        const auto result=editor_->set_selection(extend?editor_->anchor():offset,offset);
        if(result!=TextEditorResult::handled && result!=TextEditorResult::changed)
            return reject("Editor rejected the line position");
        open_=false; error_.clear(); field_.set_focused(false);
        emit(TextNavigationChanged::Focus::editor,true); return true;
    }
    bool reject(std::string error) {
        open_=true; error_=std::move(error); emit(TextNavigationChanged::Focus::query); return false;
    }
    void on_changed(std::function<void(const TextNavigationChanged&)> callback) { changed_=std::move(callback); }
private:
    static std::string_view trim(std::string_view value) {
        while(!value.empty() && (value.front()==' ' || value.front()=='\t')) value.remove_prefix(1);
        while(!value.empty() && (value.back()==' ' || value.back()=='\t')) value.remove_suffix(1);
        return value;
    }
    static bool number(std::string_view value,std::size_t& result) {
        if(value.empty()) return false;
        const auto parsed=std::from_chars(value.data(),value.data()+value.size(),result);
        return parsed.ec==std::errc{} && parsed.ptr==value.data()+value.size() && result;
    }
    void emit(TextNavigationChanged::Focus focus=TextNavigationChanged::Focus::none,bool navigated=false) {
        if(++revision_==0) ++revision_;
        event_={focus,open_,navigated,error_};
        const auto event=event_; const auto changed=changed_;
        if(changed) changed(event);
    }
    std::shared_ptr<TextEditorState> editor_;
    TextField field_;
    std::string error_;
    bool open_{};
    std::uint64_t revision_{1};
    TextNavigationChanged event_;
    std::function<void(const TextNavigationChanged&)> changed_;
};

class GoToLineBarElement : public Styled<GoToLineBarElement> {
public:
    using ChangeListener=std::function<void(const TextNavigationChanged&,EventContext&)>;
    GoToLineBarElement(std::string key,std::shared_ptr<TextEditorGoToLineState> state)
        :key_(std::move(key)),state_(std::move(state)) {
        if(key_.empty() || !state_) throw std::invalid_argument("line navigation bar requires a key and state");
        style_.width=percent(100); style_.height=cx::gpui::px(62);
    }
    GoToLineBarElement& on_changed(ChangeListener listener) { listener_=std::move(listener); return *this; }
    [[nodiscard]] Element render() const {
        const auto state=state_; const auto listener=listener_;
        const auto operate=[state,listener](auto function,EventContext& route) {
            const auto revision=state->revision(); const auto result=function();
            if(revision!=state->revision() && listener) listener(state->last_change(),route);
            return result;
        };
        auto root=div().id(key_).style(style_).flex_col().p(4).gap(4).bg(rgb(0x263447)).text_color(rgb(0xeaf0f8));
        if(!state->is_open()) { root.display(false); return root; }
        auto controls=div().id(key_+"/controls").w_full().h(30).shrink(0).flex_row().gap(4);
        auto query=Element::custom([](Size available) { return Size{available.width,30}; },
            [state](Scene& scene,Rect bounds) { state->field().layout(bounds); return state->field().paint(scene); });
        query.id(go_to_line_query_id(key_)).w(0).grow().h_full().focusable().pointer_capture().key_context("GoToLineQuery");
        query.on_focus([state,operate](const FocusEvent& event,EventContext& route) {
            const auto focused=state->field().focused(); state->field().set_focused(event.focused);
            if(focused!=state->field().focused()) (void)operate([&] { state->interaction(); return true; },route);
        });
        query.on_input([state,operate](const InputEvent& event,EventContext& route) {
            if(const auto* key=std::get_if<KeyEvent>(&event);key && key->pressed && !key->modifiers) {
                if(key->key==Key::enter) {
                    if(!state->field().composing()) (void)operate([&] { return state->submit(); },route);
                    route.prevent_default(); route.stop_propagation(); return;
                }
                if(key->key==Key::escape && !state->field().composing()) {
                    (void)operate([&] { return state->close(); },route);
                    route.prevent_default(); route.stop_propagation(); return;
                }
            }
            const auto anchor=state->field().anchor(),caret=state->field().caret();
            const auto result=state->field().handle(event);
            if(result==TextField::Result::changed) (void)operate([&] { state->edited(); return true; },route);
            else if(anchor!=state->field().anchor() || caret!=state->field().caret() ||
                    (std::holds_alternative<CompositionEvent>(event) && result==TextField::Result::handled))
                (void)operate([&] { state->interaction(); return true; },route);
            else if(result!=TextField::Result::unhandled && result!=TextField::Result::handled)
                (void)operate([&] { return state->reject(result==TextField::Result::clipboard_error?
                    state->field().last_error():"Use a single UTF-8 line of at most 64 bytes"); },route);
            if(result!=TextField::Result::unhandled) {
                if(!std::holds_alternative<PointerEvent>(event)) route.prevent_default();
                route.stop_propagation();
            }
        });
        controls.child(std::move(query));
        const auto button=[&](std::string suffix,std::string label,float width,auto action) {
            return div().id(key_+"/"+suffix).w(width).h_full().shrink(0).flex_row().items_center().justify_center()
                .bg(rgb(0x34475f)).border(1,Color{0,0,0,0}).focused_style(PaintStyle{}.border_color(rgb(0x8bbcff)))
                .on_click([operate,action](const ClickEvent& click,EventContext& route) {
                    if(click.button==MouseButton::left) { (void)operate(action,route); route.prevent_default(); route.stop_propagation(); }
                }).child(text(std::move(label)).id(key_+"/"+suffix+"/label"));
        };
        controls.child(button("go","Go",46,[state] { return state->submit(); }));
        controls.child(button("close","x",28,[state] { return state->close(); }));
        root.child(std::move(controls)).child(text(state->status()).id(key_+"/status").h(18).shrink(0).text_size(12));
        root.on_action<GoToLineSetQuery>([state,operate](const GoToLineSetQuery& action,EventContext& route) {
            (void)operate([&] { return state->set_query(action.text); },route);
        });
        root.on_action<GoToLineSubmit>([state,operate](const GoToLineSubmit&,EventContext& route) {
            (void)operate([&] { return state->submit(); },route);
        });
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        if(!base || base>std::numeric_limits<std::uint64_t>::max()-7) throw std::invalid_argument("line navigation AX IDs unavailable");
        std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
        const auto add=[&](std::string key,std::uint64_t id,AccessibilityRole role,std::string label,bool focusable=false) {
            ElementAccessibilityMetadata item; item.id=id; item.role=role; item.label=std::move(label); item.focusable=focusable;
            metadata.emplace(std::move(key),std::move(item));
        };
        add(key_,base,AccessibilityRole::Group,"Go to line");
        add(key_+"/controls",base+1,AccessibilityRole::Group,"Line controls");
        add(go_to_line_query_id(key_),base+2,AccessibilityRole::TextInput,"Line and optional column",true);
        metadata.at(go_to_line_query_id(key_)).value=state_->query();
        metadata.at(go_to_line_query_id(key_)).value_action=std::string(GoToLineSetQuery::action_name);
        add(key_+"/go",base+3,AccessibilityRole::Button,"Go to line",true);
        add(key_+"/go/label",base+4,AccessibilityRole::Label,"Go");
        add(key_+"/close",base+5,AccessibilityRole::Button,"Close line navigation",true);
        add(key_+"/close/label",base+6,AccessibilityRole::Label,"Close");
        add(key_+"/status",base+7,AccessibilityRole::Label,state_->status());
        return [metadata=std::move(metadata)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
            const auto found=metadata.find(element.id());
            return found==metadata.end()?std::nullopt:std::optional<ElementAccessibilityMetadata>{found->second};
        };
    }
private:
    std::string key_;
    std::shared_ptr<TextEditorGoToLineState> state_;
    ChangeListener listener_;
};

[[nodiscard]] inline std::optional<Action> go_to_line_accessibility_action(std::string_view name,const AccessibilityAction& request) {
    const auto* change=std::get_if<AccessibilityValueChange>(&request);
    return name==GoToLineSetQuery::action_name && change?
        std::optional<Action>{Action::of(GoToLineSetQuery{change->value})}:std::nullopt;
}

// The existing Find and editor keys remain unchanged when this outer tool bar
// is added. This lets embedding applications retain prior focus and AX routes.
class NavigableTextEditorElement : public Styled<NavigableTextEditorElement> {
public:
    NavigableTextEditorElement(std::string key,std::shared_ptr<TextEditorFindState> find,
        std::shared_ptr<TextEditorGoToLineState> navigation,std::string editor_key={},std::string label="Text editor")
        :key_(std::move(key)),editor_key_(editor_key.empty()?key_+"/editor":std::move(editor_key)),
         label_(std::move(label)),find_(std::move(find)),navigation_(std::move(navigation)) {
        if(key_.empty() || !find_ || !navigation_ || find_->editor()!=navigation_->editor())
            throw std::invalid_argument("editor tools require one shared editor");
        style_.width=percent(100); style_.height=percent(100);
    }
    NavigableTextEditorElement& on_find_changed(FindBarElement::ChangeListener listener) { find_changed_=std::move(listener); return *this; }
    NavigableTextEditorElement& on_navigation_changed(GoToLineBarElement::ChangeListener listener) {
        navigation_changed_=std::move(listener); return *this;
    }
    NavigableTextEditorElement& on_error(TextEditorElement::ErrorListener listener) { error_=std::move(listener); return *this; }
    [[nodiscard]] Element render() const {
        const auto state=navigation_; const auto find=find_; const auto listener=navigation_changed_;
        const auto report=[state,find,listener](const TextNavigationChanged& event,EventContext& route) {
            if(event.navigated) find->editor_changed(state->editor()->last_change());
            if(listener) listener(event,route);
        };
        auto root=div().id(key_+"/navigation").style(style_).flex_col().key_context("TextEditorNavigation");
        root.child(GoToLineBarElement(key_+"/goto",state).on_changed(report).render().shrink(0));
        root.child(SearchableTextEditorElement(key_,find_,editor_key_,label_).h(0).grow()
            .on_changed(find_changed_).on_error(error_).render());
        root.on_action<GoToLineOpen>([state,report](const GoToLineOpen&,EventContext& route) { (void)state->open(); report(state->last_change(),route); });
        root.on_action<GoToLineClose>([state,report](const GoToLineClose&,EventContext& route) {
            if(!state->close()) { route.propagate(); return; }
            report(state->last_change(),route);
        });
        root.on_action<EditorGoToLine>([state,report](const EditorGoToLine& action,EventContext& route) {
            (void)state->go(action.line,action.column,action.extend); report(state->last_change(),route);
        });
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        if(!base || base>std::numeric_limits<std::uint64_t>::max()-27) throw std::invalid_argument("editor navigation AX IDs unavailable");
        auto bar=GoToLineBarElement(key_+"/goto",navigation_).accessibility(base+1);
        auto editor=SearchableTextEditorElement(key_,find_,editor_key_,label_).accessibility(base+9);
        return [key=key_,base,bar=std::move(bar),editor=std::move(editor)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
            if(element.id()==key+"/navigation") {
                ElementAccessibilityMetadata item; item.id=base; item.role=AccessibilityRole::Group; item.label="Editor navigation"; return item;
            }
            if(auto item=bar(element)) return item;
            return editor(element);
        };
    }
private:
    std::string key_,editor_key_,label_;
    std::shared_ptr<TextEditorFindState> find_;
    std::shared_ptr<TextEditorGoToLineState> navigation_;
    FindBarElement::ChangeListener find_changed_;
    GoToLineBarElement::ChangeListener navigation_changed_;
    TextEditorElement::ErrorListener error_;
};

class NavigableTextEditorView {
public:
    NavigableTextEditorView(std::string key,std::shared_ptr<TextEditorFindState> find,std::shared_ptr<TextEditorGoToLineState> navigation)
        :key_(std::move(key)),find_(std::move(find)),navigation_(std::move(navigation)) {
        (void)NavigableTextEditorElement(key_,find_,navigation_);
    }
    [[nodiscard]] Element render(Context<NavigableTextEditorView>& cx) {
        return NavigableTextEditorElement(key_,find_,navigation_)
            .on_find_changed(cx.listener([](NavigableTextEditorView& self,const TextFindChanged& event,Context<NavigableTextEditorView>& cx) {
                const auto target=SearchableTextEditorElement(self.key_,self.find_).focus_target(event);
                if(!target.empty()) cx.request_focus(target);
                cx.notify();
            }))
            .on_navigation_changed(cx.listener([](NavigableTextEditorView& self,const TextNavigationChanged& event,Context<NavigableTextEditorView>& cx) {
                if(event.focus==TextNavigationChanged::Focus::query) cx.request_focus(go_to_line_query_id(self.key_+"/goto"));
                else if(event.focus==TextNavigationChanged::Focus::editor) cx.request_focus(text_editor_input_id(self.key_+"/editor"));
                cx.notify();
            })).render();
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        return NavigableTextEditorElement(key_,find_,navigation_).accessibility(base);
    }
private:
    std::string key_;
    std::shared_ptr<TextEditorFindState> find_;
    std::shared_ptr<TextEditorGoToLineState> navigation_;
};

} // namespace cx::gpui
