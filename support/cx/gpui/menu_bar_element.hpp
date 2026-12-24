#pragma once

#include "menu_view.hpp"
#include "view_context.hpp"
#include "element_accessibility.hpp"

#include <limits>
#include <map>
#include <memory>
#include <unordered_set>

namespace cx::gpui {

struct MenuBarMenu {
    std::uint64_t id{};
    std::string label;
    std::vector<MenuItem> items;
    bool enabled{true};
};
struct MenuCommand { std::string id; Action action; };
struct MenuBarOpen {
    static constexpr std::string_view action_name="gpui.menu-bar.open";
    std::uint64_t id{};
    std::string return_focus;
};
struct MenuBarClose { static constexpr std::string_view action_name="gpui.menu-bar.close"; };
struct MenuBarActivate { static constexpr std::string_view action_name="gpui.menu-bar.activate"; };
struct MenuBarChanged {
    enum class Kind { open,close,focus,selection,level,command,rejected,replaced };
    enum class Focus { none,header,item,return_target };
    Kind kind{};
    Focus focus{Focus::none};
    std::optional<std::uint64_t> menu;
    std::string target,error;
    std::optional<Action> command;
};

class MenuBarState {
public:
    using Dispatch=std::function<bool(const Action&)>;
    MenuBarState(std::vector<MenuBarMenu> menus={},std::vector<MenuCommand> commands={},Dispatch dispatch={})
        :dispatch_(std::move(dispatch)) {
        if(!valid(menus)) throw std::invalid_argument("menus require unique nonzero IDs and bounded enabled action trees");
        if(!replace_commands(std::move(commands))) throw std::invalid_argument("menu commands require unique IDs and named actions");
        menus_=std::move(menus);
        for(const auto& menu:menus_) if(menu.enabled) { focused_=menu.id; break; }
    }
    [[nodiscard]] const std::vector<MenuBarMenu>& menus() const noexcept { return menus_; }
    [[nodiscard]] std::optional<std::uint64_t> open_menu() const noexcept { return open_; }
    [[nodiscard]] std::optional<std::uint64_t> focused_menu() const noexcept { return focused_; }
    [[nodiscard]] const MenuModel* model() const noexcept { return navigation_?&*navigation_:nullptr; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] std::uint64_t level_generation() const noexcept { return generation_; }
    [[nodiscard]] const MenuBarChanged& last_change() const noexcept { return event_; }
    [[nodiscard]] const MenuBarMenu* find(std::uint64_t id) const noexcept {
        const auto found=std::find_if(menus_.begin(),menus_.end(),[id](const MenuBarMenu& menu) { return menu.id==id; });
        return found==menus_.end()?nullptr:&*found;
    }
    void set_dispatch(Dispatch dispatch) { dispatch_=std::move(dispatch); }
    void set_context(MenuActionContext context) { context_=std::move(context); }
    bool replace_commands(std::vector<MenuCommand> commands) {
        if(commands.size()>512) return false;
        std::map<std::string,Action> prepared;
        for(auto& command:commands)
            if(command.id.empty() || command.action.name.empty() ||
               !prepared.emplace(std::move(command.id),std::move(command.action)).second) return false;
        commands_=std::move(prepared); return true;
    }
    bool replace_menus(std::vector<MenuBarMenu> menus) {
        if(!valid(menus)) return false;
        menus_=std::move(menus); navigation_.reset(); open_.reset(); error_.clear();
        if(!focused_ || !find(*focused_) || !find(*focused_)->enabled) {
            focused_.reset(); for(const auto& menu:menus_) if(menu.enabled) { focused_=menu.id; break; }
        }
        advance_level(); emit(MenuBarChanged::Kind::replaced,MenuBarChanged::Focus::header); return true;
    }
    bool focus_header(std::uint64_t id) {
        const auto* menu=find(id);
        if(!menu || !menu->enabled) return false;
        if(focused_==id) return true;
        focused_=id; emit(MenuBarChanged::Kind::focus,MenuBarChanged::Focus::header,{},{},id); return true;
    }
    bool open(std::uint64_t id,std::string return_focus={},bool last=false) {
        const auto* menu=find(id);
        if(!menu || !menu->enabled) return false;
        if(open_!=id) {
            navigation_.emplace(menu->items); open_=focused_=id; advance_level();
        }
        if(!return_focus.empty()) return_=std::move(return_focus);
        if(last) (void)navigation_->select_edge(true);
        error_.clear(); emit(MenuBarChanged::Kind::open,MenuBarChanged::Focus::item); return true;
    }
    bool close(bool return_focus=true,std::string target={}) {
        if(!open_) return false;
        const auto menu=open_; navigation_.reset(); open_.reset(); error_.clear(); advance_level();
        emit(MenuBarChanged::Kind::close,return_focus?MenuBarChanged::Focus::return_target:MenuBarChanged::Focus::none,
             std::move(target),{},menu);
        return true;
    }
    bool move_header(bool reverse,bool edge=false,bool last=false) {
        if(menus_.empty()) return false;
        std::size_t start=reverse?menus_.size()-1:0;
        if(!edge) {
            const auto current=open_.value_or(focused_.value_or(0));
            const auto found=std::find_if(menus_.begin(),menus_.end(),[current](const MenuBarMenu& menu) { return menu.id==current; });
            if(found!=menus_.end()) {
                const auto index=static_cast<std::size_t>(found-menus_.begin());
                start=(index+(reverse?menus_.size()-1:1))%menus_.size();
            }
        } else { reverse=last; start=last?menus_.size()-1:0; }
        for(std::size_t step=0;step<menus_.size();++step) {
            const auto index=reverse?(start+menus_.size()-step)%menus_.size():(start+step)%menus_.size();
            if(!menus_[index].enabled) continue;
            if(open_) return open(menus_[index].id,return_);
            return focus_header(menus_[index].id);
        }
        return false;
    }
    bool move_item(bool reverse,bool edge=false,bool last=false) {
        if(!navigation_) return false;
        const auto result=edge?navigation_->select_edge(last):
            reverse?navigation_->move_previous():navigation_->move_next();
        if(!result) return false;
        error_.clear(); emit(MenuBarChanged::Kind::selection,MenuBarChanged::Focus::item); return true;
    }
    bool select_item(std::size_t index) {
        if(!navigation_) return false;
        const auto previous=navigation_->selected_index();
        const auto previous_focus=focused_;
        if(!navigation_->select(index)) return false;
        focused_=open_;
        if(previous!=navigation_->selected_index() || previous_focus!=focused_)
            emit(MenuBarChanged::Kind::selection,MenuBarChanged::Focus::item);
        return true;
    }
    bool enter() {
        if(!navigation_ || !navigation_->enter_submenu()) return false;
        error_.clear(); advance_level(); emit(MenuBarChanged::Kind::level,MenuBarChanged::Focus::item); return true;
    }
    bool leave() {
        if(!navigation_ || !navigation_->leave_submenu()) return false;
        error_.clear(); advance_level(); emit(MenuBarChanged::Kind::level,MenuBarChanged::Focus::item); return true;
    }
    bool activate() {
        if(!navigation_) return false;
        if(enter()) return true;
        const auto id=navigation_->activate();
        if(!id) return false;
        const auto registered=commands_.find(*id);
        const auto action=registered!=commands_.end()?registered->second:Action::named(*id,context_);
        const auto dispatch=dispatch_; const auto menu=open_;
        if(!dispatch || !dispatch(action)) {
            error_="Command was not accepted";
            emit(MenuBarChanged::Kind::rejected,MenuBarChanged::Focus::item,{},action); return false;
        }
        navigation_.reset(); open_.reset(); error_.clear(); advance_level();
        emit(MenuBarChanged::Kind::command,MenuBarChanged::Focus::return_target,{},action,menu); return true;
    }
    void header_bounds(Rect bounds) noexcept { header_=detail::normalized(bounds); }
    void popup_bounds(Rect bounds) noexcept { popup_=detail::normalized(bounds); }
    bool dismiss_outside(const InputEvent& event) {
        const auto* pointer=std::get_if<PointerEvent>(&event);
        if(!open_ || !pointer || pointer->kind!=PointerEvent::Kind::down || pointer->button!=MouseButton::left ||
           header_.contains(pointer->position.x,pointer->position.y) || popup_.contains(pointer->position.x,pointer->position.y))
            return false;
        return close(false);
    }
    void on_changed(std::function<void(const MenuBarChanged&)> listener) { listener_=std::move(listener); }
    void on_repaint(std::function<void()> repaint) { repaint_=std::move(repaint); }
private:
    static bool valid(const std::vector<MenuBarMenu>& menus) {
        if(menus.size()>16) return false;
        std::unordered_set<std::uint64_t> ids;
        std::size_t count=0;
        const auto tree=[&](const auto& self,const std::vector<MenuItem>& items,std::size_t depth)->bool {
            if(depth>16) return false;
            for(const auto& item:items) {
                if((item.kind!=MenuItem::Kind::action && item.kind!=MenuItem::Kind::submenu && item.kind!=MenuItem::Kind::separator) ||
                   ++count>512 || (item.kind!=MenuItem::Kind::separator && item.label.empty()) ||
                   (item.kind==MenuItem::Kind::action && item.action_id.empty())) return false;
                if(item.kind==MenuItem::Kind::submenu && !self(self,item.children,depth+1)) return false;
            }
            return true;
        };
        for(const auto& menu:menus)
            if(!menu.id || menu.label.empty() || !ids.insert(menu.id).second || !tree(tree,menu.items,0)) return false;
        return true;
    }
    void advance_level() noexcept { if(++generation_==0) ++generation_; }
    void emit(MenuBarChanged::Kind kind,MenuBarChanged::Focus focus,std::string target={},
              std::optional<Action> command={},std::optional<std::uint64_t> closed={}) {
        if(++revision_==0) ++revision_;
        event_={kind,focus,closed?closed:open_?open_:focused_,std::move(target),error_,std::move(command)};
        if(focus==MenuBarChanged::Focus::return_target && event_.target.empty()) event_.target=return_;
        const auto event=event_; const auto listener=listener_; const auto repaint=repaint_;
        if(listener) listener(event);
        if(repaint) repaint();
    }
    std::vector<MenuBarMenu> menus_;
    std::map<std::string,Action> commands_;
    std::optional<MenuModel> navigation_;
    std::optional<std::uint64_t> focused_,open_;
    std::string return_,error_;
    MenuActionContext context_;
    Dispatch dispatch_;
    Rect header_{},popup_{};
    std::uint64_t revision_{1},generation_{1};
    MenuBarChanged event_;
    std::function<void(const MenuBarChanged&)> listener_;
    std::function<void()> repaint_;
};

[[nodiscard]] inline std::string menu_bar_header_id(std::string_view key,std::uint64_t menu) {
    return std::string(key)+"/menu/"+std::to_string(menu);
}
[[nodiscard]] inline std::string menu_bar_row_prefix(std::string_view key,const MenuBarState& state) {
    auto result=menu_bar_header_id(key,state.open_menu().value_or(0));
    if(const auto* model=state.model()) for(const auto index:model->submenu_path()) result+="/item/"+std::to_string(index);
    return result;
}
[[nodiscard]] inline std::string menu_bar_focus_id(std::string_view key,const MenuBarState& state,const MenuBarChanged& event) {
    if(!event.target.empty()) return event.target;
    if(event.focus==MenuBarChanged::Focus::item && state.model() && state.model()->selected_index())
        return menu_bar_row_prefix(key,state)+"/item/"+std::to_string(*state.model()->selected_index());
    if(event.focus!=MenuBarChanged::Focus::none && event.menu) return menu_bar_header_id(key,*event.menu);
    return {};
}

struct MenuBarStyle {
    float header_height{32},menu_width{280},row_height{28},padding{6},separator_height{9},font_size{14};
    Color background{rgb(0x202a37)},foreground{rgb(0xeaf0f8)},highlight{rgb(0x3d597d)};
    Color muted{rgb(0x96a5b9)},border{rgb(0x607b9b)};
    std::size_t visible_rows{12};
};

class MenuBarElement : public Styled<MenuBarElement> {
public:
    using ChangeListener=std::function<void(const MenuBarChanged&,EventContext&)>;
    MenuBarElement(std::string key,std::shared_ptr<MenuBarState> state,MenuBarStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(options) {
        if(key_.empty() || !state_) throw std::invalid_argument("menu bar requires a key and owned state");
        for(const auto value:{options.header_height,options.menu_width,options.row_height,options.separator_height,options.font_size})
            if(!std::isfinite(value) || value<=0) throw std::invalid_argument("menu dimensions must be finite and positive");
        if(!std::isfinite(options.padding) || options.padding<0 || !options.visible_rows || options.visible_rows>64)
            throw std::invalid_argument("menu padding or visible row bound is invalid");
        style_.width=percent(100);
    }
    MenuBarElement& on_changed(ChangeListener listener) { listener_=std::move(listener); return *this; }
    MenuBarElement& tab_exit(std::string next,std::string previous={}) {
        next_=std::move(next); previous_=std::move(previous); return *this;
    }
    [[nodiscard]] Element render() const {
        const auto state=state_; const auto listener=listener_;
        const auto operate=[state,listener](auto function,EventContext& route) {
            const auto revision=state->revision();
            const bool result=function();
            if(revision!=state->revision() && listener) listener(state->last_change(),route);
            return result;
        };
        const auto observe_focus=[state,operate,key=key_](const FocusEvent& event,EventContext& route) {
            if(!event.focused && state->open_menu() && event.related_target!=key &&
               !event.related_target.starts_with(key+"/"))
                (void)operate([&] { return state->close(false); },route);
        };
        auto root=div().id(key_).style(style_).flex_col().key_context("MenuBar").text_size(options_.font_size)
            .text_color(options_.foreground);
        auto header=Element::custom([](Size) { return Size{}; },
            [state](Scene&,Rect bounds) { state->header_bounds(bounds); return true; });
        header.id(key_+"/bar").w_full().h(options_.header_height).shrink(0).flex_row().focusable().bg(options_.background);
        header.on_focus(observe_focus);
        for(const auto& menu:state->menus()) {
            const auto id=menu.id;
            const auto key=menu_bar_header_id(key_,id);
            auto button=div().id(key).h_full().shrink(0).flex_row().items_center().px(10).enabled(menu.enabled)
                .bg(state->open_menu()==id?options_.highlight:options_.background)
                .focused_style(PaintStyle{}.border_color(options_.border)).border(1,Color{0,0,0,0})
                .child(text(menu.label).id(key+"/label"));
            button.on_click([state,operate,id,key](const ClickEvent& click,EventContext& route) {
                if(click.button!=MouseButton::left) return;
                (void)operate([&] { return state->open_menu()==id?state->close(true):state->open(id,key); },route);
                route.prevent_default(); route.stop_propagation();
            });
            button.on_focus([state,operate,observe_focus,id](const FocusEvent& focus,EventContext& route) {
                if(focus.focused) (void)operate([&] { return state->focus_header(id); },route);
                else observe_focus(focus,route);
            });
            header.child(std::move(button));
        }
        root.child(std::move(header));
        if(const auto* model=state->model()) {
            const auto generation=state->level_generation();
            const bool nested=!model->submenu_path().empty();
            const auto selected=model->selected_index().value_or(0);
            const auto first=selected>=options_.visible_rows?selected-options_.visible_rows+1:0;
            const auto last=std::min(model->items().size(),first+options_.visible_rows);
            float height=2*options_.padding+2+(nested?options_.row_height:0)+(state->error().empty()?0:24);
            for(auto index=first;index<last;++index) {
                const auto& item=model->items()[index];
                height+=item.kind==MenuItem::Kind::separator?options_.separator_height:options_.row_height;
            }
            if(model->items().empty()) height+=options_.row_height;
            auto popup=Element::custom([](Size) { return Size{}; },
                [state](Scene&,Rect bounds) { state->popup_bounds(bounds); return true; });
            popup.id(key_+"/popup").w(options_.menu_width).h(height).shrink(0).p(options_.padding)
                .flex_col().bg(options_.background).border(1,options_.border);
            if(nested) {
                auto back=div().id(key_+"/back").w_full().h(options_.row_height).shrink(0)
                    .child(text("< Back").id(key_+"/back-label"));
                back.on_click([state,operate](const ClickEvent& click,EventContext& route) {
                    if(click.button==MouseButton::left) { (void)operate([&] { return state->leave(); },route); route.stop_propagation(); }
                });
                back.on_focus(observe_focus); popup.child(std::move(back));
            }
            const auto prefix=menu_bar_row_prefix(key_,*state);
            for(std::size_t index=first;index<last;++index) {
                const auto& item=model->items()[index];
                const auto key=prefix+"/item/"+std::to_string(index);
                if(item.kind==MenuItem::Kind::separator) {
                    popup.child(div().id(key).w_full().h(options_.separator_height).shrink(0)
                        .child(div().id(key+"/line").w_full().h(1).bg(options_.border)));
                    continue;
                }
                auto row=div().id(key).w_full().h(options_.row_height).shrink(0).flex_row().items_center().px(4)
                    .enabled(item.enabled).bg(model->selected_index()==index?options_.highlight:options_.background)
                    .focused_style(PaintStyle{}.border_color(options_.border)).border(1,Color{0,0,0,0})
                    .child(text((item.checked?"* ":"")+item.label).id(key+"/label").grow())
                    .child(text(item.kind==MenuItem::Kind::submenu?">":item.accelerator).id(key+"/shortcut").text_color(options_.muted));
                row.on_click([state,operate,index,generation](const ClickEvent& click,EventContext& route) {
                    if(click.button!=MouseButton::left || state->level_generation()!=generation) return;
                    (void)operate([&] { return state->select_item(index) && state->activate(); },route);
                    route.prevent_default(); route.stop_propagation();
                });
                row.on_focus([state,operate,observe_focus,index,generation](const FocusEvent& focus,EventContext& route) {
                    if(focus.focused && state->level_generation()==generation)
                        (void)operate([&] { return state->select_item(index); },route);
                    else if(!focus.focused) observe_focus(focus,route);
                });
                popup.child(std::move(row));
            }
            if(model->items().empty()) popup.child(text("No menu items").id(key_+"/empty").h(options_.row_height).shrink(0));
            if(!state->error().empty()) popup.child(text(state->error()).id(key_+"/error").h(24).shrink(0).text_color(rgb(0xffb1a6)));
            root.child(std::move(popup));
        }
        root.on_input([state,operate,key=key_,next=next_,previous=previous_](const InputEvent& event,EventContext& route) {
            if(const auto* pointer=std::get_if<PointerEvent>(&event)) {
                if(state->open_menu() && pointer->kind==PointerEvent::Kind::wheel && pointer->wheel_y!=0 &&
                   operate([&] { return state->move_item(pointer->wheel_y<0); },route)) {
                    route.prevent_default(); route.stop_propagation();
                }
                return;
            }
            const auto* press=std::get_if<KeyEvent>(&event);
            const auto shift=static_cast<std::uint8_t>(Modifier::shift);
            if(!press || !press->pressed || (press->modifiers && !(press->key==Key::tab && press->modifiers==shift))) return;
            bool handled=false;
            switch(press->key) {
            case Key::down: handled=operate([&] { return state->open_menu() && state->open_menu()==state->focused_menu()?state->move_item(false):
                state->focused_menu() && state->open(*state->focused_menu(),menu_bar_header_id(key,*state->focused_menu())); },route); break;
            case Key::up: handled=operate([&] { return state->open_menu() && state->open_menu()==state->focused_menu()?state->move_item(true):
                state->focused_menu() && state->open(*state->focused_menu(),menu_bar_header_id(key,*state->focused_menu()),true); },route); break;
            case Key::home: handled=operate([&] { return state->open_menu()?state->move_item(false,true,false):state->move_header(false,true,false); },route); break;
            case Key::end: handled=operate([&] { return state->open_menu()?state->move_item(false,true,true):state->move_header(false,true,true); },route); break;
            case Key::right: handled=operate([&] { return state->open_menu() && state->enter()?true:state->move_header(false); },route); break;
            case Key::left: handled=operate([&] { return state->open_menu() && state->leave()?true:state->move_header(true); },route); break;
            case Key::escape: handled=operate([&] { return state->leave() || state->close(true); },route); break;
            case Key::enter: case Key::space:
                if(state->open_menu() && !press->repeat) {
                    (void)operate([&] { return state->activate(); },route); handled=true;
                } break;
            case Key::tab:
                if(state->open_menu()) {
                    const auto target=press->modifiers==shift?previous:next;
                    handled=operate([&] { return state->close(true,target); },route);
                } break;
            default: return;
            }
            if(handled) { route.prevent_default(); route.stop_propagation(); }
        });
        root.on_action<MenuBarOpen>([state,operate,key=key_](const MenuBarOpen& action,EventContext& route) {
            if(!operate([&] { return state->open(action.id,action.return_focus.empty()?menu_bar_header_id(key,action.id):action.return_focus); },route))
                route.propagate();
        });
        root.on_action<MenuBarClose>([state,operate](const MenuBarClose&,EventContext& route) {
            if(!operate([&] { return state->close(true); },route)) route.propagate();
        });
        root.on_action<MenuBarActivate>([state,operate](const MenuBarActivate&,EventContext& route) {
            if(!operate([&] { return state->activate(); },route)) route.propagate();
        });
        return root;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        if(!base || base>std::numeric_limits<std::uint64_t>::max()-7) throw std::invalid_argument("menu AX base is unavailable");
        std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
        const auto add=[&](std::string key,std::uint64_t id,AccessibilityRole role,std::string label,
                           bool focusable=false,bool checked=false,bool selected=false,bool expanded=false) {
            ElementAccessibilityMetadata item;
            item.id=id; item.role=role; item.label=std::move(label); item.focusable=focusable;
            item.checked=checked; item.selected=selected; item.expanded=expanded;
            metadata.emplace(std::move(key),std::move(item));
        };
        add(key_,base,AccessibilityRole::Group,"Menus");
        add(key_+"/bar",base+1,AccessibilityRole::MenuBar,"Application menus",true);
        add(key_+"/popup",base+2,AccessibilityRole::Menu,"Open menu");
        add(key_+"/back",base+3,AccessibilityRole::MenuItem,"Back to parent menu",true);
        add(key_+"/back-label",base+4,AccessibilityRole::Label,"Back");
        add(key_+"/empty",base+5,AccessibilityRole::Label,"No menu items");
        add(key_+"/error",base+6,AccessibilityRole::Label,state_->error());
        for(const auto& menu:state_->menus()) {
            const auto available=std::numeric_limits<std::uint64_t>::max()-base;
            if(available<2055 || menu.id-1>(available-2055)/2048) throw std::overflow_error("menu AX IDs exhausted");
            const auto first=base+8+(menu.id-1)*2048;
            const auto key=menu_bar_header_id(key_,menu.id);
            add(key,first,AccessibilityRole::MenuItem,menu.label,true,false,state_->focused_menu()==menu.id,state_->open_menu()==menu.id);
            add(key+"/label",first+1,AccessibilityRole::Label,menu.label);
            std::uint64_t node=0;
            const auto walk=[&](const auto& self,const std::vector<MenuItem>& items,const std::string& prefix)->void {
                for(std::size_t index=0;index<items.size();++index) {
                    const auto& item=items[index];
                    const auto row=prefix+"/item/"+std::to_string(index);
                    const auto number=first+2+node++*3;
                    const bool selected=state_->open_menu()==menu.id && state_->model() &&
                        row==menu_bar_row_prefix(key_,*state_)+"/item/"+std::to_string(state_->model()->selected_index().value_or(items.size()));
                    add(row,number,item.kind==MenuItem::Kind::separator?AccessibilityRole::Separator:AccessibilityRole::MenuItem,
                        item.label,item.kind!=MenuItem::Kind::separator,item.checked,selected);
                    add(row+(item.kind==MenuItem::Kind::separator?"/line":"/label"),number+1,
                        item.kind==MenuItem::Kind::separator?AccessibilityRole::Separator:AccessibilityRole::Label,item.label);
                    if(item.kind!=MenuItem::Kind::separator)
                        add(row+"/shortcut",number+2,AccessibilityRole::Label,item.accelerator);
                    if(item.kind==MenuItem::Kind::submenu) self(self,item.children,row);
                }
            };
            walk(walk,menu.items,key);
        }
        return [metadata=std::move(metadata)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
            const auto found=metadata.find(element.id());
            return found==metadata.end()?std::nullopt:std::optional<ElementAccessibilityMetadata>{found->second};
        };
    }
private:
    std::string key_,next_,previous_;
    std::shared_ptr<MenuBarState> state_;
    MenuBarStyle options_;
    ChangeListener listener_;
};

class MenuBarView {
public:
    MenuBarView(std::string key,std::shared_ptr<MenuBarState> state,MenuBarStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(options) {
        (void)MenuBarElement(key_,state_,options_);
    }
    [[nodiscard]] const std::shared_ptr<MenuBarState>& state() const noexcept { return state_; }
    [[nodiscard]] Element render(Context<MenuBarView>& cx) {
        auto bar=MenuBarElement(key_,state_,options_);
        bar.on_changed(cx.listener([](MenuBarView& self,const MenuBarChanged& event,Context<MenuBarView>& cx) {
            const auto focus=menu_bar_focus_id(self.key_,*self.state_,event);
            if(!focus.empty()) cx.request_focus(focus);
            cx.notify();
        }));
        auto result=bar.render();
        result.capture_input(cx.listener([](MenuBarView& self,const InputEvent& event,Context<MenuBarView>& cx) {
            if(self.state_->dismiss_outside(event)) cx.notify();
        }));
        return result;
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        return MenuBarElement(key_,state_,options_).accessibility(base);
    }
private:
    std::string key_;
    std::shared_ptr<MenuBarState> state_;
    MenuBarStyle options_;
};

} // namespace cx::gpui
