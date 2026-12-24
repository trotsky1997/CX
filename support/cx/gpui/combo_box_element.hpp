#pragma once

#include "menu_model.hpp"
#include "text_field.hpp"
#include "view_context.hpp"
#include "element_accessibility.hpp"

#include <algorithm>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace cx::gpui {

struct ComboBoxItem {
    std::uint64_t id{};
    std::string label;
    std::string value;
    bool enabled{true};
};
struct ComboBoxSelectionChanged {
    std::optional<std::uint64_t> previous,selected;
    std::optional<ComboBoxItem> item;
};
struct ComboBoxChanged {
    enum class Kind { items, open, cancel, blur_close, commit, selection, query, highlight, focus };
    Kind kind{};
    std::optional<std::uint64_t> selected,highlighted;
    bool open{};
};
struct ComboBoxOpen { static constexpr std::string_view action_name="gpui.combo.open"; };
struct ComboBoxClose { static constexpr std::string_view action_name="gpui.combo.close"; };
struct ComboBoxChoose {
    static constexpr std::string_view action_name="gpui.combo.choose";
    std::uint64_t id{};
};
struct ComboBoxSetQuery {
    static constexpr std::string_view action_name="gpui.combo.query";
    std::string text;
};

[[nodiscard]] inline WidgetStyle combo_box_query_style() {
    WidgetStyle style;
    style.foreground=rgb(0xeef2f7); style.background=rgb(0x18202b);
    style.disabled_foreground=rgb(0x85909d); style.disabled_background=style.background;
    style.hover_background=style.background; style.focus_color=rgb(0x8bbcff);
    style.padding=6;
    return style;
}

// Owns options, committed selection and a bounded single-line search field.
// MenuModel supplies navigation over the filtered enabled options.
class ComboBoxState {
public:
    static constexpr std::size_t capacity=4096;
    ComboBoxState(ViewId query_id,std::vector<ComboBoxItem> items={},
                  std::size_t visible_rows=8,std::size_t query_bytes=256,
                  WidgetStyle query_style=combo_box_query_style())
        :field_(query_id,std::move(query_style),query_bytes),visible_rows_(visible_rows) {
        if(!query_id || !visible_rows || visible_rows>256 || !valid_items(items))
            throw std::invalid_argument("combo box requires unique items and bounded query/list state");
        items_=std::move(items); rebuild(false);
    }
    [[nodiscard]] const std::vector<ComboBoxItem>& items() const noexcept { return items_; }
    [[nodiscard]] const std::string& query() const noexcept { return field_.text(); }
    [[nodiscard]] bool is_open() const noexcept { return open_; }
    [[nodiscard]] std::optional<std::uint64_t> selected() const noexcept { return selected_; }
    [[nodiscard]] const ComboBoxItem* selected_item() const noexcept {
        return selected_?find(*selected_):nullptr;
    }
    [[nodiscard]] std::optional<std::uint64_t> highlighted() const noexcept {
        const auto index=menu_.selected_index();
        return index && *index<filtered_.size()?std::optional<std::uint64_t>{items_[filtered_[*index]].id}:std::nullopt;
    }
    [[nodiscard]] std::size_t filtered_size() const noexcept { return filtered_.size(); }
    [[nodiscard]] std::size_t visible_limit() const noexcept { return visible_rows_; }
    [[nodiscard]] std::size_t window_first() const noexcept { return window_first_; }
    [[nodiscard]] std::size_t window_last() const noexcept { return std::min(filtered_.size(),window_first_+visible_rows_); }
    [[nodiscard]] const ComboBoxItem& filtered_item(std::size_t index) const { return items_.at(filtered_.at(index)); }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const ComboBoxChanged& last_change() const noexcept { return event_; }

    bool set_items(std::vector<ComboBoxItem> items) {
        if(!valid_items(items)) return false;
        const auto previous=selected_;
        items_=std::move(items);
        if(selected_) {
            const auto item=find(*selected_);
            if(!item || !item->enabled) selected_.reset();
        }
        rebuild(false);
        emit(ComboBoxChanged::Kind::items,previous); return true;
    }
    bool select(std::optional<std::uint64_t> id) {
        if(id) { const auto item=find(*id); if(!item || !item->enabled) return false; }
        if(selected_==id) return true;
        const auto previous=selected_;
        selected_=id; rebuild(false);
        emit(ComboBoxChanged::Kind::selection,previous); return true;
    }
    bool open() {
        if(open_) return true;
        (void)field_.set_text({});
        open_=true; window_first_=0; rebuild(false);
        emit(ComboBoxChanged::Kind::open,selected_); return true;
    }
    bool close(bool return_focus=true) {
        if(!open_) return true;
        open_=false; field_.set_focused(false);
        emit(return_focus?ComboBoxChanged::Kind::cancel:ComboBoxChanged::Kind::blur_close,selected_);
        return true;
    }
    bool toggle() { return open_?close():open(); }
    bool set_query(std::string_view query) {
        if(field_.set_text(query)!=TextField::Result::changed) return false;
        window_first_=0; rebuild(false);
        emit(ComboBoxChanged::Kind::query,selected_); return true;
    }
    bool move(bool reverse=false) {
        const auto previous=highlighted();
        const bool valid=reverse?menu_.move_previous():menu_.move_next();
        reveal_highlight();
        if(previous!=highlighted()) emit(ComboBoxChanged::Kind::highlight,selected_);
        return valid;
    }
    bool edge(bool last) {
        for(std::size_t step=0;step<filtered_.size();++step) {
            const auto index=last?filtered_.size()-1-step:step;
            if(items_[filtered_[index]].enabled) return highlight(items_[filtered_[index]].id);
        }
        return false;
    }
    bool highlight(std::uint64_t id) {
        const auto previous=highlighted();
        for(std::size_t index=0;index<filtered_.size();++index) if(items_[filtered_[index]].id==id) {
            if(!select_menu_index(index)) return false;
            reveal_highlight();
            if(previous!=highlighted()) emit(ComboBoxChanged::Kind::highlight,selected_);
            return true;
        }
        return false;
    }
    bool commit(std::uint64_t id) {
        const auto item=find(id);
        if(!item || !item->enabled) return false;
        const auto previous=selected_;
        selected_=id; open_=false; field_.set_focused(false); rebuild(false);
        emit(ComboBoxChanged::Kind::commit,previous); return true;
    }
    bool commit_highlighted() {
        const auto id=highlighted();
        return menu_.activate() && id && commit(*id);
    }
    void layout_query(Rect bounds) { field_.set_bounds(detail::normalized(bounds)); }
    [[nodiscard]] bool paint_query(Scene& scene) const { return field_.paint(scene); }
    void focus_query(bool value) {
        const bool previous=field_.focused();
        field_.set_focused(value);
        if(previous!=field_.focused()) emit(ComboBoxChanged::Kind::focus,selected_);
    }
    bool handle_query(const InputEvent& event) {
        if(field_.composing())
            if(const auto* key=std::get_if<KeyEvent>(&event);key && key->pressed && key->modifiers==0 &&
               (key->key==Key::enter || key->key==Key::up || key->key==Key::down)) return true;
        const auto text=field_.text();
        const auto anchor=field_.anchor(),caret=field_.caret();
        const bool composing=field_.composing(),focused=field_.focused();
        const auto result=field_.handle(event);
        if(field_.text()!=text) {
            window_first_=0; rebuild(false);
            emit(ComboBoxChanged::Kind::query,selected_);
        } else if(anchor!=field_.anchor() || caret!=field_.caret() ||
                  composing!=field_.composing() || focused!=field_.focused() ||
                  (std::holds_alternative<CompositionEvent>(event) && result==TextField::Result::handled))
            emit(ComboBoxChanged::Kind::focus,selected_);
        return result!=TextField::Result::unhandled;
    }
    void on_changed(std::function<void(const ComboBoxChanged&)> listener) { observer_=std::move(listener); }
    void on_selection_changed(std::function<void(const ComboBoxSelectionChanged&)> listener) { selected_listener_=std::move(listener); }
    void on_repaint(std::function<void()> listener) { repaint_=std::move(listener); }
private:
    static bool valid_items(const std::vector<ComboBoxItem>& items) {
        if(items.size()>capacity) return false;
        std::unordered_set<std::uint64_t> ids;
        for(const auto& item:items) if(!ids.insert(item.id).second) return false;
        return true;
    }
    const ComboBoxItem* find(std::uint64_t id) const noexcept {
        const auto it=std::find_if(items_.begin(),items_.end(),[id](const ComboBoxItem& item) { return item.id==id; });
        return it==items_.end()?nullptr:&*it;
    }
    static unsigned char fold(unsigned char value) noexcept {
        return value>='A' && value<='Z'?static_cast<unsigned char>(value-'A'+'a'):value;
    }
    static bool matches(std::string_view text,std::string_view query) noexcept {
        return query.empty() || std::search(text.begin(),text.end(),query.begin(),query.end(),
            [](unsigned char a,unsigned char b) { return fold(a)==fold(b); })!=text.end();
    }
    bool select_menu_index(std::size_t index) {
        if(index>=filtered_.size() || !items_[filtered_[index]].enabled) return false;
        for(std::size_t step=0;step<filtered_.size();++step) {
            if(menu_.selected_index()==index) return true;
            if(!menu_.move_next()) return false;
        }
        return menu_.selected_index()==index;
    }
    void rebuild(bool preserve=true) {
        const auto old=preserve?highlighted():std::nullopt;
        filtered_.clear();
        std::vector<MenuItem> menu;
        for(std::size_t index=0;index<items_.size();++index) {
            const auto& item=items_[index];
            if(!matches(item.label,query()) && !matches(item.value,query())) continue;
            filtered_.push_back(index);
            menu.push_back(MenuItem::action(item.label,std::to_string(item.id),{},item.enabled,selected_==item.id));
        }
        menu_=MenuModel(std::move(menu));
        const auto preferred=old?old:selected_;
        if(preferred) for(std::size_t index=0;index<filtered_.size();++index)
            if(items_[filtered_[index]].id==*preferred) { (void)select_menu_index(index); break; }
        reveal_highlight();
    }
    void reveal_highlight() {
        const auto maximum=filtered_.size()>visible_rows_?filtered_.size()-visible_rows_:0;
        window_first_=std::min(window_first_,maximum);
        if(const auto index=menu_.selected_index()) {
            if(*index<window_first_) window_first_=*index;
            else if(*index>=window_first_+visible_rows_) window_first_=*index-visible_rows_+1;
        }
    }
    void emit(ComboBoxChanged::Kind kind,std::optional<std::uint64_t> previous) {
        if(++revision_==0) ++revision_;
        event_={kind,selected_,highlighted(),open_};
        const auto event=event_;
        const auto observer=observer_; const auto selection=selected_listener_; const auto repaint=repaint_;
        ComboBoxSelectionChanged selected{previous,selected_,{}};
        if(const auto item=selected_item()) selected.item=*item;
        if(previous!=selected_ && selection) selection(selected);
        if(observer) observer(event);
        if(repaint) repaint();
    }
    std::vector<ComboBoxItem> items_;
    std::vector<std::size_t> filtered_;
    MenuModel menu_{std::vector<MenuItem>{}};
    TextField field_;
    std::optional<std::uint64_t> selected_;
    std::size_t visible_rows_,window_first_{};
    bool open_{};
    std::uint64_t revision_{1};
    ComboBoxChanged event_{};
    std::function<void(const ComboBoxChanged&)> observer_;
    std::function<void(const ComboBoxSelectionChanged&)> selected_listener_;
    std::function<void()> repaint_;
};

struct ComboBoxStyle {
    float width{240},trigger_height{36},search_height{32},row_height{28},padding{4};
    Color trigger{rgb(0x293546)},menu{rgb(0x202a37)},highlight{rgb(0x3b587c)};
    Color foreground{rgb(0xf0f4fa)},muted{rgb(0x8995a4)},border{rgb(0x607b9b)},hover{rgb(0x354961)};
    bool searchable{true};
    std::string placeholder{"Choose an item"},empty_text{"No matching items"},label{"Selection"};
};
[[nodiscard]] inline std::string combo_box_trigger_id(std::string_view key) { return std::string(key)+"/trigger"; }
[[nodiscard]] inline std::string combo_box_query_id(std::string_view key) { return std::string(key)+"/query"; }
[[nodiscard]] inline std::string combo_box_option_id(std::string_view key,std::uint64_t id) {
    return std::string(key)+"/option/"+std::to_string(id);
}
[[nodiscard]] inline std::optional<Action> combo_box_accessibility_action(
    std::string_view name,const AccessibilityAction& request) {
    const auto* value=std::get_if<AccessibilityValueChange>(&request);
    return name==ComboBoxSetQuery::action_name && value?
        std::optional<Action>{Action::of(ComboBoxSetQuery{value->value})}:std::nullopt;
}

class ComboBoxAccessibilityIds {
public:
    explicit ComboBoxAccessibilityIds(std::uint64_t base):base_(base) {
        if(!base || base>std::numeric_limits<std::uint64_t>::max()-7)
            throw std::invalid_argument("combo accessibility IDs require available space");
    }
    [[nodiscard]] std::uint64_t root() const noexcept { return base_; }
    [[nodiscard]] std::uint64_t trigger() const noexcept { return base_+1; }
    [[nodiscard]] std::uint64_t trigger_label() const noexcept { return base_+2; }
    [[nodiscard]] std::uint64_t menu() const noexcept { return base_+3; }
    [[nodiscard]] std::uint64_t query() const noexcept { return base_+4; }
    [[nodiscard]] std::uint64_t list() const noexcept { return base_+5; }
    [[nodiscard]] std::uint64_t empty() const noexcept { return base_+6; }
    [[nodiscard]] std::uint64_t option(std::uint64_t id) const { return part(id,0); }
    [[nodiscard]] std::uint64_t option_label(std::uint64_t id) const { return part(id,1); }
private:
    std::uint64_t part(std::uint64_t id,std::uint64_t offset) const {
        const auto available=std::numeric_limits<std::uint64_t>::max()-base_;
        if(available<8+offset || id>(available-8-offset)/2)
            throw std::overflow_error("combo option accessibility ID space exhausted");
        return base_+8+id*2+offset;
    }
    std::uint64_t base_;
};

class ComboBoxElement : public Styled<ComboBoxElement> {
public:
    using ChangeListener=std::function<void(const ComboBoxChanged&,EventContext&)>;
    using SelectionListener=std::function<void(const ComboBoxSelectionChanged&,EventContext&)>;
    ComboBoxElement(std::string key,std::shared_ptr<ComboBoxState> state,ComboBoxStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        if(key_.empty() || !state_) throw std::invalid_argument("combo box requires a key and owned state");
        for(const auto value:{options_.width,options_.trigger_height,options_.search_height,options_.row_height})
            if(!std::isfinite(value) || value<=0) throw std::invalid_argument("combo dimensions must be finite and positive");
        if(!std::isfinite(options_.padding) || options_.padding<0) throw std::invalid_argument("combo padding is invalid");
        style_.width=cx::gpui::px(options_.width);
    }
    ComboBoxElement& on_changed(ChangeListener listener) { changed_=std::move(listener); return *this; }
    ComboBoxElement& on_selection_changed(SelectionListener listener) { selected_=std::move(listener); return *this; }
    [[nodiscard]] Element render() const {
        const auto state=state_;
        const auto changed=changed_;
        const auto selected=selected_;
        const auto operate=[state,changed,selected](auto function,EventContext& context) {
            const auto before=state->revision();
            const auto previous=state->selected();
            if(!function()) return false;
            if(previous!=state->selected() && selected) {
                ComboBoxSelectionChanged event{previous,state->selected(),{}};
                if(const auto item=state->selected_item()) event.item=*item;
                selected(event,context);
            }
            if(before!=state->revision() && changed) changed(state->last_change(),context);
            return true;
        };
        const auto focus=[state,operate,key=key_](bool query,const FocusEvent& event,EventContext& context) {
            (void)operate([&] {
                if(query) state->focus_query(event.focused);
                const bool internal=event.related_target==key || event.related_target.starts_with(key+"/");
                if(!event.focused && !internal && state->is_open()) return state->close(false);
                return true;
            },context);
        };
        auto root=div().id(key_).style(style_).flex_col().gap(2).key_context("ComboBox");
        root.on_action<ComboBoxOpen>([state,operate](const ComboBoxOpen&,EventContext& context) {
            (void)operate([&] { return state->open(); },context);
        });
        root.on_action<ComboBoxClose>([state,operate](const ComboBoxClose&,EventContext& context) {
            (void)operate([&] { return state->close(); },context);
        });
        root.on_action<ComboBoxChoose>([state,operate](const ComboBoxChoose& action,EventContext& context) {
            if(!operate([&] { return state->commit(action.id); },context)) context.propagate();
        });
        root.on_action<ComboBoxSetQuery>([state,operate](const ComboBoxSetQuery& action,EventContext& context) {
            if(!operate([&] { return state->set_query(action.text); },context)) context.propagate();
        });
        root.on_input([state,operate](const InputEvent& event,EventContext& context) {
            const auto* key=std::get_if<KeyEvent>(&event);
            if(!key || !key->pressed || key->modifiers) return;
            bool handled=false;
            switch(key->key) {
            case Key::down: case Key::up:
                if(!state->is_open()) (void)operate([&] { return state->open(); },context);
                else (void)operate([&] { return state->move(key->key==Key::up); },context);
                handled=true; break;
            case Key::enter:
                if(!state->is_open()) (void)operate([&] { return state->open(); },context);
                else (void)operate([&] { return state->commit_highlighted(); },context);
                handled=true; break;
            case Key::escape:
                if(state->is_open()) { (void)operate([&] { return state->close(); },context); handled=true; }
                break;
            case Key::home: case Key::end:
                if(state->is_open()) {
                    (void)operate([&] { return state->edge(key->key==Key::end); },context); handled=true;
                }
                break;
            default: return;
            }
            if(handled) { context.prevent_default(); context.stop_propagation(); }
        });
        const auto item=state->selected_item();
        const auto label=item?item->label:options_.placeholder;
        const auto trigger_id=combo_box_trigger_id(key_);
        auto trigger=div().id(trigger_id).w_full().h(options_.trigger_height).shrink(0)
            .flex_row().items_center().px(8).bg(options_.trigger).text_color(options_.foreground)
            .border(1,options_.border).hover(PaintStyle{}.bg(options_.hover))
            .child(text(label+(state->is_open()?" \u25b4":" \u25be")).id(trigger_id+"/label"))
            .on_click([state,operate](const ClickEvent& event,EventContext& context) {
                if(event.button==MouseButton::left) { (void)operate([&] { return state->toggle(); },context); context.stop_propagation(); }
            });
        trigger.on_focus([focus](const FocusEvent& event,EventContext& context) { focus(false,event,context); });
        trigger.on_input([state,operate](const InputEvent& event,EventContext& context) {
            const auto* key=std::get_if<KeyEvent>(&event);
            if(key && key->pressed && !key->repeat && !key->modifiers &&
               (key->key==Key::enter || key->key==Key::space)) {
                (void)operate([&] { return state->toggle(); },context);
                context.prevent_default(); context.stop_propagation();
            }
        });
        root.child(std::move(trigger));
        if(state->is_open()) {
            auto menu=div().id(key_+"/menu").w_full().flex_col().p(options_.padding).gap(2).shrink(0).bg(options_.menu);
            if(options_.searchable) {
                auto query=Element::custom([](Size) { return Size{}; },
                    [state](Scene& scene,Rect bounds) { state->layout_query(bounds); return state->paint_query(scene); });
                query.id(combo_box_query_id(key_)).w_full().h(options_.search_height).shrink(0).focusable().pointer_capture();
                query.on_focus([focus](const FocusEvent& event,EventContext& context) { focus(true,event,context); });
                query.on_input([state,operate](const InputEvent& event,EventContext& context) {
                    if(operate([&] { return state->handle_query(event); },context)) {
                        if(!std::holds_alternative<PointerEvent>(event)) context.prevent_default();
                        context.stop_propagation();
                    }
                });
                menu.child(std::move(query));
            }
            auto list=div().id(key_+"/list").w_full().flex_col().shrink(0);
            if(!state->filtered_size()) list.child(text(options_.empty_text).id(key_+"/empty").h(options_.row_height).text_color(options_.muted));
            for(auto index=state->window_first();index<state->window_last();++index) {
                const auto& item=state->filtered_item(index);
                const auto option_id=combo_box_option_id(key_,item.id);
                auto option=div().id(option_id).w_full().h(options_.row_height).shrink(0).flex_row().items_center().px(8)
                    .bg(state->highlighted()==item.id?options_.highlight:options_.menu)
                    .text_color(item.enabled?options_.foreground:options_.muted).enabled(item.enabled)
                    .hover(PaintStyle{}.bg(options_.hover))
                    .child(text(item.label).id(option_id+"/label"))
                    .on_click([state,operate,id=item.id](const ClickEvent& event,EventContext& context) {
                        if(event.button==MouseButton::left && operate([&] { return state->commit(id); },context))
                            context.stop_propagation();
                    });
                option.on_focus([focus](const FocusEvent& event,EventContext& context) { focus(false,event,context); });
                option.on_input([state,operate,id=item.id](const InputEvent& event,EventContext& context) {
                    const auto* key=std::get_if<KeyEvent>(&event);
                    if(key && key->pressed && !key->repeat && !key->modifiers &&
                       (key->key==Key::enter || key->key==Key::space)) {
                        (void)operate([&] { return state->commit(id); },context);
                        context.prevent_default(); context.stop_propagation();
                    }
                });
                list.child(std::move(option));
            }
            menu.child(std::move(list)); root.child(std::move(menu));
        }
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        const ComboBoxAccessibilityIds ids(base);
        std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
        const auto add=[&](std::string id,std::uint64_t numeric,AccessibilityRole role,std::string label,
                           bool focusable=false,bool selected=false,std::string value={}) {
            ElementAccessibilityMetadata info;
            info.id=numeric; info.role=role; info.label=std::move(label); info.value=std::move(value);
            info.focusable=focusable; info.selected=selected; metadata.emplace(std::move(id),std::move(info));
        };
        add(key_,ids.root(),AccessibilityRole::Group,options_.label);
        const auto selected=state_->selected_item();
        add(combo_box_trigger_id(key_),ids.trigger(),AccessibilityRole::ComboBox,options_.label,true,false,
            selected?selected->label:std::string{});
        metadata.at(combo_box_trigger_id(key_)).expanded=state_->is_open();
        add(combo_box_trigger_id(key_)+"/label",ids.trigger_label(),AccessibilityRole::Label,
            selected?selected->label:options_.placeholder);
        add(key_+"/menu",ids.menu(),AccessibilityRole::Group,"Selection menu");
        add(combo_box_query_id(key_),ids.query(),AccessibilityRole::TextInput,"Filter "+options_.label,true,false,state_->query());
        metadata.at(combo_box_query_id(key_)).value_action=std::string(ComboBoxSetQuery::action_name);
        add(key_+"/list",ids.list(),AccessibilityRole::ListBox,options_.label);
        add(key_+"/empty",ids.empty(),AccessibilityRole::Label,options_.empty_text);
        for(auto index=state_->window_first();state_->is_open() && index<state_->window_last();++index) {
            const auto& item=state_->filtered_item(index);
            const auto option_id=combo_box_option_id(key_,item.id);
            add(option_id,ids.option(item.id),AccessibilityRole::Option,item.label,true,state_->selected()==item.id,item.value);
            add(option_id+"/label",ids.option_label(item.id),AccessibilityRole::Label,item.label);
        }
        return [metadata=std::move(metadata)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
            const auto found=metadata.find(element.id());
            return found==metadata.end()?std::nullopt:std::optional<ElementAccessibilityMetadata>{found->second};
        };
    }
private:
    std::string key_;
    std::shared_ptr<ComboBoxState> state_;
    ComboBoxStyle options_;
    ChangeListener changed_;
    SelectionListener selected_;
};

[[nodiscard]] inline Element combo_box_element(std::string key,std::shared_ptr<ComboBoxState> state,ComboBoxStyle options={}) {
    return ComboBoxElement(std::move(key),std::move(state),std::move(options)).render();
}
[[nodiscard]] inline Element select_element(std::string key,std::shared_ptr<ComboBoxState> state,ComboBoxStyle options={}) {
    options.searchable=false;
    return combo_box_element(std::move(key),std::move(state),std::move(options));
}

class ComboBoxView : public Styled<ComboBoxView> {
public:
    ComboBoxView(std::string key,std::shared_ptr<ComboBoxState> state,ComboBoxStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        (void)ComboBoxElement(key_,state_,options_); style_.width=cx::gpui::px(options_.width);
    }
    [[nodiscard]] const std::shared_ptr<ComboBoxState>& state() const noexcept { return state_; }
    [[nodiscard]] const std::string& key() const noexcept { return key_; }
    [[nodiscard]] Element render(Context<ComboBoxView>& context) {
        auto component=ComboBoxElement(key_,state_,options_);
        component.style(style_);
        component.on_changed(context.listener(
            [](ComboBoxView& self,const ComboBoxChanged& event,Context<ComboBoxView>& cx) {
                if(event.kind==ComboBoxChanged::Kind::open || event.kind==ComboBoxChanged::Kind::query ||
                   event.kind==ComboBoxChanged::Kind::highlight)
                    cx.request_focus(self.options_.searchable?combo_box_query_id(self.key_):combo_box_trigger_id(self.key_));
                else if(event.kind==ComboBoxChanged::Kind::commit || event.kind==ComboBoxChanged::Kind::cancel)
                    cx.request_focus(combo_box_trigger_id(self.key_));
                cx.notify();
            }));
        return component.render();
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        return ComboBoxElement(key_,state_,options_).accessibility(base);
    }
private:
    std::string key_;
    std::shared_ptr<ComboBoxState> state_;
    ComboBoxStyle options_;
};
[[nodiscard]] inline ComboBoxView select_view(std::string key,std::shared_ptr<ComboBoxState> state,ComboBoxStyle options={}) {
    options.searchable=false; return ComboBoxView(std::move(key),std::move(state),std::move(options));
}

} // namespace cx::gpui
