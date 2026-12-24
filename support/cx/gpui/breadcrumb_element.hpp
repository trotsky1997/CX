#pragma once

#include "view_context.hpp"
#include "element_accessibility.hpp"

#include <cmath>
#include <limits>
#include <memory>
#include <unordered_set>

namespace cx::gpui {

struct BreadcrumbItem {
    std::uint64_t id{};
    std::string label,value;
    bool enabled{true};
};
struct BreadcrumbChanged {
    enum class Kind { path,focus,navigate };
    Kind kind{};
    std::optional<std::uint64_t> previous,current,focused;
    std::vector<BreadcrumbItem> path; // Owning prefix for application navigation.
};
struct BreadcrumbActivate {
    static constexpr std::string_view action_name="gpui.breadcrumb.activate";
    std::uint64_t id{};
};
struct BreadcrumbFocus {
    static constexpr std::string_view action_name="gpui.breadcrumb.focus";
    std::uint64_t id{};
};
struct BreadcrumbSetPath {
    static constexpr std::string_view action_name="gpui.breadcrumb.path";
    std::vector<BreadcrumbItem> path;
};
[[nodiscard]] inline std::string breadcrumb_item_id(std::string_view key,std::uint64_t id) {
    return std::string(key)+"/item/"+std::to_string(id);
}

class BreadcrumbState {
public:
    enum class Direction { previous,next,first,last };
    static constexpr std::size_t capacity=256;
    using Listener=std::function<void(const BreadcrumbChanged&)>;
    explicit BreadcrumbState(std::vector<BreadcrumbItem> path={}) {
        if(!valid(path)) throw std::invalid_argument("breadcrumb requires at most 256 unique nonzero item IDs");
        path_=std::move(path); choose_focus();
    }
    [[nodiscard]] const std::vector<BreadcrumbItem>& path() const noexcept { return path_; }
    [[nodiscard]] std::optional<std::uint64_t> current() const noexcept {
        return path_.empty()?std::nullopt:std::optional<std::uint64_t>{path_.back().id};
    }
    [[nodiscard]] std::optional<std::uint64_t> focused() const noexcept { return focused_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const BreadcrumbChanged& last_change() const noexcept { return event_; }
    [[nodiscard]] const BreadcrumbItem* find(std::uint64_t id) const noexcept {
        const auto item=std::find_if(path_.begin(),path_.end(),[id](const BreadcrumbItem& item) { return item.id==id; });
        return item==path_.end()?nullptr:&*item;
    }
    bool set_path(std::vector<BreadcrumbItem> path) {
        if(!valid(path)) return false;
        const auto previous=current();
        path_=std::move(path);
        const auto* focus=focused_?find(*focused_):nullptr;
        if(!focus || !focus->enabled) choose_focus();
        emit(BreadcrumbChanged::Kind::path,previous);
        return true;
    }
    bool focus(std::uint64_t id) {
        const auto* item=find(id);
        if(!item || !item->enabled) return false;
        if(focused_==id) return true;
        const auto previous=focused_;
        focused_=id; emit(BreadcrumbChanged::Kind::focus,previous); return true;
    }
    bool move(Direction direction) {
        if(path_.empty()) return false;
        const bool reverse=direction==Direction::previous || direction==Direction::last;
        const bool edge=direction==Direction::first || direction==Direction::last;
        std::ptrdiff_t index=reverse?static_cast<std::ptrdiff_t>(path_.size())-1:0;
        if(!edge && focused_) {
            const auto item=std::find_if(path_.begin(),path_.end(),[&](const BreadcrumbItem& item) { return item.id==*focused_; });
            if(item!=path_.end()) index=std::distance(path_.begin(),item)+(reverse?-1:1);
        }
        for(;index>=0 && static_cast<std::size_t>(index)<path_.size();index+=reverse?-1:1)
            if(path_[static_cast<std::size_t>(index)].enabled) return focus(path_[static_cast<std::size_t>(index)].id);
        return false;
    }
    bool activate(std::uint64_t id) {
        const auto item=std::find_if(path_.begin(),path_.end(),[id](const BreadcrumbItem& item) { return item.id==id; });
        if(item==path_.end() || !item->enabled) return false;
        if(current()==id) return focus(id);
        const auto previous=current();
        path_.erase(item+1,path_.end()); focused_=id;
        emit(BreadcrumbChanged::Kind::navigate,previous);
        return true;
    }
    void on_navigate(Listener listener) { navigate_=std::move(listener); }
    void on_changed(Listener listener) { listener_=std::move(listener); }
    void on_repaint(std::function<void()> repaint) { repaint_=std::move(repaint); }
private:
    static bool valid(const std::vector<BreadcrumbItem>& path) {
        if(path.size()>capacity) return false;
        std::unordered_set<std::uint64_t> ids;
        for(const auto& item:path) if(!item.id || !ids.insert(item.id).second) return false;
        return true;
    }
    void choose_focus() noexcept {
        focused_.reset();
        for(auto item=path_.rbegin();item!=path_.rend();++item)
            if(item->enabled) { focused_=item->id; return; }
    }
    void emit(BreadcrumbChanged::Kind kind,std::optional<std::uint64_t> previous) {
        if(++revision_==0) ++revision_;
        event_={kind,previous,current(),focused_,path_};
        const auto value=event_; const auto listener=listener_; const auto navigate=navigate_; const auto repaint=repaint_;
        if(kind==BreadcrumbChanged::Kind::navigate && navigate) navigate(value);
        if(listener) listener(value);
        if(repaint) repaint();
    }
    std::vector<BreadcrumbItem> path_;
    std::optional<std::uint64_t> focused_;
    std::uint64_t revision_{1};
    BreadcrumbChanged event_;
    Listener listener_,navigate_;
    std::function<void()> repaint_;
};

struct BreadcrumbStyle {
    float height{34},padding{8},gap{4},font_size{14};
    Color background{rgb(0x202a37)},foreground{rgb(0xeef3fa)},muted{rgb(0x94a3b8)};
    Color current{rgb(0x344a64)},hover{rgb(0x3c536f)},focus{rgb(0x8bbcff)};
    std::string separator{"/"},label{"Location"},empty_label{"No location"};
};

class BreadcrumbElement : public Styled<BreadcrumbElement> {
public:
    using ChangeListener=std::function<void(const BreadcrumbChanged&,EventContext&)>;
    BreadcrumbElement(std::string key,std::shared_ptr<BreadcrumbState> state,BreadcrumbStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        if(key_.empty() || !state_) throw std::invalid_argument("breadcrumb requires a key and owned path");
        for(const auto value:{options_.height,options_.padding,options_.gap,options_.font_size})
            if(!std::isfinite(value) || value<0) throw std::invalid_argument("breadcrumb dimensions must be finite and nonnegative");
        style_.width=percent(100); style_.height=cx::gpui::px(options_.height);
        style_.gap=options_.gap;
    }
    BreadcrumbElement& on_changed(ChangeListener listener) { listener_=std::move(listener); return *this; }
    [[nodiscard]] Element render() const {
        const auto state=state_; const auto listener=listener_;
        const auto operate=[state,listener](auto function,EventContext& route) {
            const auto revision=state->revision();
            if(!function()) return false;
            if(revision!=state->revision() && listener) listener(state->last_change(),route);
            return true;
        };
        auto root=div().id(key_).style(style_).flex_row().items_center().focusable().key_context("Breadcrumb")
            .bg(options_.background).text_color(options_.foreground).text_size(options_.font_size);
        if(state->path().empty()) root.child(text(options_.empty_label).id(key_+"/empty").text_color(options_.muted));
        for(std::size_t index=0;index<state->path().size();++index) {
            const auto& item=state->path()[index];
            const auto key=breadcrumb_item_id(key_,item.id);
            if(index) root.child(text(options_.separator).id(key+"/separator").h_full().shrink(0).text_color(options_.muted));
            auto button=div().id(key).h_full().shrink(0).flex_row().items_center().px(options_.padding)
                .enabled(item.enabled).bg(state->current()==item.id?options_.current:options_.background)
                .hover(PaintStyle{}.bg(options_.hover)).focused_style(PaintStyle{}.border_color(options_.focus))
                .border(1,Color{0,0,0,0}).child(text(item.label).id(key+"/label"));
            button.on_click([state,operate,id=item.id](const ClickEvent& click,EventContext& route) {
                if(click.button==MouseButton::left && operate([&] { return state->activate(id); },route)) {
                    route.prevent_default(); route.stop_propagation();
                }
            });
            button.on_focus([state,operate,id=item.id](const FocusEvent& focus,EventContext& route) {
                if(focus.focused) (void)operate([&] { return state->focus(id); },route);
            });
            root.child(std::move(button));
        }
        root.on_input([state,operate](const InputEvent& event,EventContext& route) {
            const auto* key=std::get_if<KeyEvent>(&event);
            if(!key || !key->pressed || key->modifiers) return;
            BreadcrumbState::Direction direction;
            switch(key->key) {
            case Key::left: direction=BreadcrumbState::Direction::previous; break;
            case Key::right: direction=BreadcrumbState::Direction::next; break;
            case Key::home: direction=BreadcrumbState::Direction::first; break;
            case Key::end: direction=BreadcrumbState::Direction::last; break;
            default: return;
            }
            if(operate([&] { return state->move(direction); },route)) {
                route.prevent_default(); route.stop_propagation();
            }
        });
        root.on_action<BreadcrumbActivate>([state,operate](const BreadcrumbActivate& action,EventContext& route) {
            if(!operate([&] { return state->activate(action.id); },route)) route.propagate();
        });
        root.on_action<BreadcrumbFocus>([state,operate](const BreadcrumbFocus& action,EventContext& route) {
            if(!operate([&] { return state->focus(action.id); },route)) route.propagate();
        });
        root.on_action<BreadcrumbSetPath>([state,operate](const BreadcrumbSetPath& action,EventContext& route) {
            if(!operate([&] { return state->set_path(action.path); },route)) route.propagate();
        });
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        if(!base || base==std::numeric_limits<std::uint64_t>::max())
            throw std::invalid_argument("breadcrumb accessibility IDs require available space");
        std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
        ElementAccessibilityMetadata root,empty;
        root.id=base; root.role=AccessibilityRole::Group; root.label=options_.label; root.focusable=true;
        metadata.emplace(key_,std::move(root));
        empty.id=base+1; empty.role=AccessibilityRole::Label; empty.label=options_.empty_label;
        metadata.emplace(key_+"/empty",std::move(empty));
        for(const auto& item:state_->path()) {
            const auto available=std::numeric_limits<std::uint64_t>::max()-base;
            if(available<4 || item.id-1>(available-4)/3)
                throw std::overflow_error("breadcrumb accessibility IDs exhausted");
            const auto start=base+2+(item.id-1)*3;
            const auto key=breadcrumb_item_id(key_,item.id);
            ElementAccessibilityMetadata button,label,separator;
            button.id=start; button.role=AccessibilityRole::Button; button.label=item.label;
            button.focusable=true; button.value=item.value; button.selected=state_->current()==item.id;
            if(button.selected) button.label+=" (current location)";
            label.id=start+1; label.role=AccessibilityRole::Label; label.label=item.label;
            separator.id=start+2; separator.role=AccessibilityRole::Label; separator.label=options_.separator;
            metadata.emplace(key,std::move(button)); metadata.emplace(key+"/label",std::move(label));
            metadata.emplace(key+"/separator",std::move(separator));
        }
        return [metadata=std::move(metadata)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
            const auto found=metadata.find(element.id());
            return found==metadata.end()?std::nullopt:std::optional<ElementAccessibilityMetadata>{found->second};
        };
    }
private:
    std::string key_;
    std::shared_ptr<BreadcrumbState> state_;
    BreadcrumbStyle options_;
    ChangeListener listener_;
};

class BreadcrumbView : public Styled<BreadcrumbView> {
public:
    BreadcrumbView(std::string key,std::shared_ptr<BreadcrumbState> state,BreadcrumbStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        (void)BreadcrumbElement(key_,state_,options_);
        style_.width=percent(100); style_.height=cx::gpui::px(options_.height); style_.gap=options_.gap;
    }
    [[nodiscard]] const std::shared_ptr<BreadcrumbState>& state() const noexcept { return state_; }
    [[nodiscard]] const std::string& key() const noexcept { return key_; }
    [[nodiscard]] Element render(Context<BreadcrumbView>& cx) {
        auto element=BreadcrumbElement(key_,state_,options_);
        element.style(style_).on_changed(cx.listener(
            [](BreadcrumbView& self,const BreadcrumbChanged& event,Context<BreadcrumbView>& cx) {
                cx.request_focus(event.focused?breadcrumb_item_id(self.key_,*event.focused):self.key_);
                cx.notify();
            }));
        return element.render();
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        return BreadcrumbElement(key_,state_,options_).accessibility(base);
    }
private:
    std::string key_;
    std::shared_ptr<BreadcrumbState> state_;
    BreadcrumbStyle options_;
};

} // namespace cx::gpui
