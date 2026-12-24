#pragma once

#include "tabs.hpp"
#include "view_context.hpp"
#include "element_accessibility.hpp"

#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace cx::gpui {

struct TabSelectionChanged {
    Tabs::Id previous{};
    Tabs::Id selected{};
};
struct SelectTab {
    static constexpr std::string_view action_name="gpui.tabs.select";
    Tabs::Id id{};
};
struct NextTab { static constexpr std::string_view action_name="gpui.tabs.next"; };
struct PreviousTab { static constexpr std::string_view action_name="gpui.tabs.previous"; };

[[nodiscard]] inline std::string tab_view_tab_id(std::string_view key,Tabs::Id id) {
    return std::string(key)+"/tab/"+std::to_string(id);
}
[[nodiscard]] inline std::string tab_view_panel_id(std::string_view key,Tabs::Id id) {
    return std::string(key)+"/panel/"+std::to_string(id);
}

// UI-thread state. Tabs owns titles/identity/MRU order; this state owns every
// page or page renderer, including inactive pages. Only the active page renders.
class TabViewState {
public:
    using Content=std::function<Element()>;
    using SelectionObserver=std::function<void(const TabSelectionChanged&)>;

    [[nodiscard]] const Tabs& tabs() const noexcept { return tabs_; }
    [[nodiscard]] Tabs::Id active() const noexcept { return tabs_.active(); }
    [[nodiscard]] bool empty() const noexcept { return tabs_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return tabs_.size(); }

    Tabs::Id open(std::string title,Content content,bool pinned=false) {
        if(!content) throw std::invalid_argument("tab content renderer is required");
        const auto previous=active();
        const auto id=tabs_.open(std::move(title),pinned);
        if(!id) return 0;
        try { contents_.emplace(id,std::move(content)); }
        catch(...) { (void)tabs_.close(id); throw; }
        changed(previous,true);
        return id;
    }
    Tabs::Id open(std::string title,Element content,bool pinned=false) {
        return open(std::move(title),[content=std::move(content)] { return content; },pinned);
    }
    template<class T,class Function>
        requires std::invocable<Function&,T&>
    Tabs::Id open_view(std::string title,std::shared_ptr<T> view,Function render,bool pinned=false) {
        if(!view) throw std::invalid_argument("tab content view is required");
        return open(std::move(title),
            [view=std::move(view),render=std::move(render)]() mutable -> Element {
                return std::invoke(render,*view);
            },pinned);
    }
    template<class T>
    Tabs::Id open_view(std::string title,std::shared_ptr<T> view,bool pinned=false) {
        return open_view(std::move(title),std::move(view),[](T& value) -> Element { return value.render(); },pinned);
    }

    bool select(Tabs::Id id) {
        const auto previous=active();
        if(!tabs_.select(id)) return false;
        changed(previous,false);
        return true;
    }
    bool close(Tabs::Id id) {
        const auto previous=active();
        if(!tabs_.close(id)) return false;
        contents_.erase(id);
        changed(previous,true);
        return true;
    }
    bool set_pinned(Tabs::Id id,bool pinned) {
        if(!tabs_.set_pinned(id,pinned)) return false;
        changed(active(),true);
        return true;
    }
    bool reorder(Tabs::Id id,std::size_t index) {
        if(!tabs_.reorder(id,index)) return false;
        changed(active(),true);
        return true;
    }
    [[nodiscard]] Tabs::Id adjacent(Tabs::Id from,bool reverse=false) const noexcept {
        const auto& entries=tabs_.entries();
        if(entries.empty()) return 0;
        auto found=std::find_if(entries.begin(),entries.end(),[from](const Tabs::Tab& tab) { return tab.id==from; });
        if(found==entries.end()) return 0;
        const auto index=static_cast<std::size_t>(found-entries.begin());
        return entries[(index+(reverse?entries.size()-1:1))%entries.size()].id;
    }
    bool next() { const auto id=adjacent(active()); return id && select(id); }
    bool previous() { const auto id=adjacent(active(),true); return id && select(id); }
    bool first() { return !empty() && select(tabs_.entries().front().id); }
    bool last() { return !empty() && select(tabs_.entries().back().id); }

    [[nodiscard]] Element render_active() const {
        const auto found=contents_.find(active());
        if(found==contents_.end()) throw std::logic_error("active tab has no owned content");
        return found->second();
    }
    void on_selection_changed(SelectionObserver observer) { selection_=std::move(observer); }
    // A raw ElementTree host can request its next frame here. View<T> callers
    // retain the normal explicit Context::notify rule for programmatic updates.
    void on_repaint(std::function<void()> listener) { repaint_=std::move(listener); }

private:
    void changed(Tabs::Id previous,bool redraw) const {
        const TabSelectionChanged event{previous,active()};
        const auto selection=selection_;
        const auto repaint=repaint_;
        if(previous!=event.selected && selection) selection(event);
        if((redraw || previous!=event.selected) && repaint) repaint();
    }
    Tabs tabs_;
    std::map<Tabs::Id,Content> contents_;
    SelectionObserver selection_;
    std::function<void()> repaint_;
};

struct TabViewStyle {
    float header_height{36};
    float tab_width{144};
    float gap{2};
    float content_padding{8};
    float font_size{14};
    Color bar{rgb(0x20242c)};
    Color inactive{rgb(0x2a2f39)};
    Color active{rgb(0x3b4659)};
    Color foreground{rgb(0xf1f3f6)};
    Color hover{rgb(0x394454)};
    Color focus{rgb(0x79aaff)};
    Color panel{rgb(0x181c23)};
    std::string empty_text{"No open tabs"};
    std::string accessible_label{"Tabs"};
};

// IDs remain stable across tab selection/reorder. Callers assign a disjoint
// nonzero base per component and a separate domain for their content elements.
class TabViewAccessibilityIds {
public:
    explicit TabViewAccessibilityIds(std::uint64_t base):base_(base) {
        if(!base || base>std::numeric_limits<std::uint64_t>::max()-3)
            throw std::invalid_argument("tab accessibility base has no available IDs");
    }
    [[nodiscard]] std::uint64_t root() const noexcept { return base_; }
    [[nodiscard]] std::uint64_t list() const noexcept { return base_+1; }
    [[nodiscard]] std::uint64_t empty() const noexcept { return base_+2; }
    [[nodiscard]] std::uint64_t empty_label() const noexcept { return base_+3; }
    [[nodiscard]] std::uint64_t tab(Tabs::Id id) const { return part(id,0); }
    [[nodiscard]] std::uint64_t label(Tabs::Id id) const { return part(id,1); }
    [[nodiscard]] std::uint64_t panel(Tabs::Id id) const { return part(id,2); }
private:
    std::uint64_t part(Tabs::Id id,std::uint64_t offset) const {
        const auto remaining=std::numeric_limits<std::uint64_t>::max()-base_;
        if(!id || remaining<4+offset || id-1>(remaining-4-offset)/3)
            throw std::overflow_error("tab accessibility ID space exhausted");
        return base_+4+(id-1)*3+offset;
    }
    std::uint64_t base_;
};

// Capture a snapshot of generated metadata. User content retains its own IDs
// and supplies metadata through fallback, as for other declarative elements.
[[nodiscard]] inline ElementAccessibilityMetadataLookup tab_view_accessibility(
    std::string key,const TabViewState& state,std::uint64_t base,
    ElementAccessibilityMetadataLookup fallback={},std::string label="Tabs") {
    TabViewAccessibilityIds ids(base);
    std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
    const auto add=[&](std::string key,std::uint64_t id,AccessibilityRole role,std::string label,
                       bool focusable=false,bool selected=false) {
        ElementAccessibilityMetadata info;
        info.id=id; info.role=role; info.label=std::move(label);
        info.focusable=focusable; info.selected=selected;
        metadata.emplace(std::move(key),std::move(info));
    };
    add(key,ids.root(),AccessibilityRole::Group,label);
    add(key+"/tab-list",ids.list(),AccessibilityRole::TabList,label);
    add(key+"/empty",ids.empty(),AccessibilityRole::Group,"Empty tab view");
    add(key+"/empty-label",ids.empty_label(),AccessibilityRole::Label,"");
    for(const auto& tab:state.tabs().entries()) {
        const auto button=tab_view_tab_id(key,tab.id);
        add(button,ids.tab(tab.id),AccessibilityRole::Tab,tab.title,true,tab.id==state.active());
        add(button+"/label",ids.label(tab.id),AccessibilityRole::Label,tab.title);
        add(tab_view_panel_id(key,tab.id),ids.panel(tab.id),AccessibilityRole::TabPanel,tab.title);
    }
    return [metadata=std::move(metadata),fallback=std::move(fallback)](const Element& element)
        ->std::optional<ElementAccessibilityMetadata> {
        const auto found=metadata.find(element.id());
        if(found!=metadata.end()) return found->second;
        return fallback?fallback(element):std::nullopt;
    };
}

class TabViewElement : public Styled<TabViewElement> {
public:
    using SelectionListener=std::function<void(const TabSelectionChanged&,EventContext&)>;
    TabViewElement(std::string key,std::shared_ptr<TabViewState> state,TabViewStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        if(key_.empty() || !state_) throw std::invalid_argument("tab view requires a key and owned state");
        require_dimension(options_.header_height,true); require_dimension(options_.tab_width,true);
        require_dimension(options_.font_size,true); require_dimension(options_.gap,false);
        require_dimension(options_.content_padding,false);
        style_.width=percent(100); style_.height=percent(100);
    }
    TabViewElement& on_selection_changed(SelectionListener listener) {
        listener_=std::move(listener); return *this;
    }
    TabViewElement& on_tab_activated(SelectionListener listener) {
        activated_=std::move(listener); return *this;
    }
    // Per-frame composition overrides do not mutate the owned tab model.
    TabViewElement& active_content(TabViewState::Content content) {
        content_=std::move(content); return *this;
    }
    TabViewElement& tab_accessory(std::function<std::optional<Element>(Tabs::Id)> render) {
        accessory_=std::move(render); return *this;
    }
    [[nodiscard]] Element render() const {
        const auto state=state_;
        const auto listener=listener_;
        const auto activated=activated_;
        const auto activate=[state,listener,activated](Tabs::Id id,EventContext& context) {
            const auto previous=state->active();
            if(!state->select(id)) return false;
            const TabSelectionChanged changed{previous,state->active()};
            if(previous!=changed.selected && listener) listener(changed,context);
            if(activated) activated(changed,context);
            return true;
        };
        auto root=div().id(key_).style(style_).flex_col().key_context("TabView");
        root.on_action<SelectTab>([activate](const SelectTab& action,EventContext& context) {
            if(!activate(action.id,context)) context.propagate();
        });
        root.on_action<NextTab>([state,activate](const NextTab&,EventContext& context) {
            if(!activate(state->adjacent(state->active()),context)) context.propagate();
        });
        root.on_action<PreviousTab>([state,activate](const PreviousTab&,EventContext& context) {
            if(!activate(state->adjacent(state->active(),true),context)) context.propagate();
        });
        root.on_input([state,activate](const InputEvent& event,EventContext& context) {
            const auto* key=std::get_if<KeyEvent>(&event);
            const auto control=static_cast<std::uint8_t>(Modifier::control);
            const auto shifted=control|Modifier::shift;
            if(!key || !key->pressed || key->key!=Key::tab ||
               (key->modifiers!=control && key->modifiers!=shifted)) return;
            if(activate(state->adjacent(state->active(),key->modifiers==shifted),context)) {
                context.prevent_default(); context.stop_propagation();
            }
        });
        auto bar=div().id(key_+"/tab-list").w_full().h(options_.header_height)
            .flex_row().gap(options_.gap).shrink(0).bg(options_.bar);
        for(const auto& tab:state->tabs().entries()) {
            const auto id=tab.id;
            const auto button_id=tab_view_tab_id(key_,id);
            auto button=div().id(button_id).w(options_.tab_width).h_full().shrink(1)
                .flex_row().items_center().justify_center().px(8)
                .bg(id==state->active()?options_.active:options_.inactive)
                .text_color(options_.foreground).text_size(options_.font_size)
                .hover(PaintStyle{}.bg(options_.hover))
                .focused_style(PaintStyle{}.border_color(options_.focus))
                .border(1,id==state->active()?options_.focus:options_.bar)
                .child(text((tab.pinned?"\u2022 ":"")+tab.title).id(button_id+"/label"));
            if(accessory_) {
                auto accessory=accessory_(id);
                if(accessory) button.child(std::move(*accessory));
            }
            button.on_click([id,activate](const ClickEvent& event,EventContext& context) {
                if(event.button==MouseButton::left && activate(id,context)) {
                    context.prevent_default(); context.stop_propagation();
                }
            });
            button.on_input([state,activate](const InputEvent& event,EventContext& context) {
                const auto* key=std::get_if<KeyEvent>(&event);
                if(!key || !key->pressed || key->modifiers || state->empty()) return;
                Tabs::Id selected=0;
                switch(key->key) {
                case Key::left: selected=state->adjacent(state->active(),true); break;
                case Key::right: selected=state->adjacent(state->active()); break;
                case Key::home: selected=state->tabs().entries().front().id; break;
                case Key::end: selected=state->tabs().entries().back().id; break;
                default: return;
                }
                if(activate(selected,context)) { context.prevent_default(); context.stop_propagation(); }
            });
            bar.child(std::move(button));
        }
        root.child(std::move(bar));
        if(state->empty()) {
            root.child(div().id(key_+"/empty").w_full().grow().p(options_.content_padding)
                .bg(options_.panel).text_color(options_.foreground)
                .child(text(options_.empty_text).id(key_+"/empty-label")));
        } else {
            root.child(div().id(tab_view_panel_id(key_,state->active())).w_full().grow().shrink(1)
                .flex_col().p(options_.content_padding).bg(options_.panel)
                .text_color(options_.foreground).child(content_?content_():state->render_active()));
        }
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(
        std::uint64_t base,ElementAccessibilityMetadataLookup fallback={}) const {
        return tab_view_accessibility(key_,*state_,base,std::move(fallback),options_.accessible_label);
    }
private:
    static void require_dimension(float value,bool positive) {
        if(!std::isfinite(value) || value<0 || (positive && value==0))
            throw std::invalid_argument("tab view dimensions must be finite and positive");
    }
    std::string key_;
    std::shared_ptr<TabViewState> state_;
    TabViewStyle options_;
    SelectionListener listener_;
    SelectionListener activated_;
    TabViewState::Content content_;
    std::function<std::optional<Element>(Tabs::Id)> accessory_;
};

[[nodiscard]] inline Element tab_view_element(std::string key,std::shared_ptr<TabViewState> state,
                                               TabViewStyle options={}) {
    return TabViewElement(std::move(key),std::move(state),std::move(options)).render();
}

// A ready Render model. Event-driven selections explicitly notify its View;
// programmatic updates use the same View::update / Context::notify contract.
class TabView : public Styled<TabView> {
public:
    TabView(std::string key,std::shared_ptr<TabViewState> state,TabViewStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        (void)TabViewElement(key_,state_,options_);
        style_.width=percent(100); style_.height=percent(100);
    }
    [[nodiscard]] const std::shared_ptr<TabViewState>& state() const noexcept { return state_; }
    [[nodiscard]] const std::string& key() const noexcept { return key_; }
    [[nodiscard]] Element render(Context<TabView>& context) {
        auto component=TabViewElement(key_,state_,options_);
        component.style(style_);
        component.on_selection_changed(context.listener(
            [](TabView& self,const TabSelectionChanged& changed,Context<TabView>& cx) {
                cx.request_focus(tab_view_tab_id(self.key_,changed.selected));
                cx.notify();
            }));
        return component.render();
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(
        std::uint64_t base,ElementAccessibilityMetadataLookup fallback={}) const {
        return tab_view_accessibility(key_,*state_,base,std::move(fallback),options_.accessible_label);
    }
private:
    std::string key_;
    std::shared_ptr<TabViewState> state_;
    TabViewStyle options_;
};

} // namespace cx::gpui
