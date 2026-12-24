#pragma once

#include "dock_workbench.hpp"

#include <limits>
#include <unordered_map>

namespace cx::gpui {

struct DockOpenPanel {
    static constexpr std::string_view action_name="gpui.dock.open";
    std::string id;
    std::optional<DockRegion> region;
};
struct DockClosePanel {
    static constexpr std::string_view action_name="gpui.dock.close";
    std::string id; // Empty selects the workbench's active panel.
};
struct DockMovePanel {
    static constexpr std::string_view action_name="gpui.dock.move";
    std::string id;
    DockRegion region{DockRegion::center};
    std::optional<std::size_t> index;
};
struct DockActivatePanel {
    static constexpr std::string_view action_name="gpui.dock.activate";
    std::string id;
};

[[nodiscard]] inline std::string dock_region_id(std::string_view key,DockRegion region) {
    return std::string(key)+"/region/"+std::string(dock_region_name(region));
}
[[nodiscard]] inline std::string dock_split_id(std::string_view key,DockSplit split) {
    return std::string(key)+"/split/"+std::string(dock_split_name(split));
}
[[nodiscard]] inline std::string dock_panel_element_id(std::string_view key,std::string_view panel) {
    return std::string(key)+"/panel/"+std::string(panel);
}
[[nodiscard]] inline std::string dock_panel_close_id(std::string_view key,std::string_view panel) {
    return std::string(key)+"/close/"+std::string(panel);
}
[[nodiscard]] inline std::string dock_panel_tab_id(
    std::string_view key,const DockWorkbenchState& state,std::string_view panel) {
    const auto info=state.panel(panel);
    return info && info->open?tab_view_tab_id(dock_region_id(key,info->region),info->tab):std::string{};
}

struct DockWorkbenchStyle {
    TabViewStyle tabs;
    SplitPaneStyle split;
    bool show_toolbar{true},show_closed_panels{true};
    float toolbar_height{30};
    Color background{rgb(0x171c24)},toolbar{rgb(0x232d39)},button{rgb(0x35465b)};
    Color foreground{rgb(0xe9eff8)},hover{rgb(0x4a6281)};
};

class DockWorkbenchElement : public Styled<DockWorkbenchElement> {
public:
    using ChangeListener=std::function<void(const DockWorkbenchChanged&,EventContext&)>;
    DockWorkbenchElement(std::string key,std::shared_ptr<DockWorkbenchState> state,DockWorkbenchStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        if(key_.empty() || !state_) throw std::invalid_argument("workbench requires a key and owned state");
        if(!std::isfinite(options_.toolbar_height) || options_.toolbar_height<=0)
            throw std::invalid_argument("workbench toolbar height must be finite and positive");
        options_.split.collapsible_first=false;
        style_.width=percent(100); style_.height=percent(100);
    }
    DockWorkbenchElement& on_changed(ChangeListener listener) { listener_=std::move(listener); return *this; }
    [[nodiscard]] Element render() const {
        const auto state=state_;
        const auto listener=listener_;
        const auto operate=[state,listener](auto function,EventContext& routing) {
            const auto before=state->revision();
            if(!function()) return false;
            if(before!=state->revision() && listener) listener(state->last_change(),routing);
            return true;
        };
        auto root=div().id(key_).style(style_).flex_col().focusable()
            .bg(options_.background).key_context("DockWorkbench");
        root.on_action<DockOpenPanel>([state,operate](const DockOpenPanel& action,EventContext& routing) {
            if(!operate([&] { return state->open_panel(action.id,action.region); },routing)) routing.propagate();
        });
        root.on_action<DockClosePanel>([state,operate](const DockClosePanel& action,EventContext& routing) {
            const auto id=action.id.empty()?state->active_panel():action.id;
            if(!operate([&] { return state->close_panel(id); },routing)) routing.propagate();
        });
        root.on_action<DockMovePanel>([state,operate](const DockMovePanel& action,EventContext& routing) {
            const auto id=action.id.empty()?state->active_panel():action.id;
            if(!operate([&] { return state->move_panel(id,action.region,action.index); },routing)) routing.propagate();
        });
        root.on_action<DockActivatePanel>([state,operate](const DockActivatePanel& action,EventContext& routing) {
            if(!operate([&] { return state->activate_panel(action.id); },routing)) routing.propagate();
        });
        if(options_.show_toolbar) {
            auto bar=div().id(key_+"/toolbar").w_full().h(options_.toolbar_height).shrink(0)
                .flex_row().gap(4).bg(options_.toolbar).text_color(options_.foreground);
            for(const auto target:{DockRegion::left,DockRegion::center,DockRegion::right,DockRegion::bottom}) {
                const auto name=std::string(dock_region_name(target));
                auto button=tool_button(key_+"/move/"+name,"Move "+name);
                const auto active=state->panel(state->active_panel());
                button.enabled(active && active->open && active->region!=target);
                button.on_click([state,operate,target](const ClickEvent& click,EventContext& routing) {
                    const auto id=state->active_panel();
                    if(click.button==MouseButton::left &&
                       operate([&] { return state->move_panel(id,target); },routing)) {
                        routing.prevent_default(); routing.stop_propagation();
                    }
                });
                bar.child(std::move(button));
            }
            auto close=tool_button(key_+"/close-active","Close panel");
            const auto active=state->panel(state->active_panel());
            close.enabled(active && active->open && active->closable);
            close.on_click([state,operate](const ClickEvent& click,EventContext& routing) {
                const auto id=state->active_panel();
                if(click.button==MouseButton::left &&
                   operate([&] { return state->close_panel(id); },routing)) {
                    routing.prevent_default(); routing.stop_propagation();
                }
            });
            root.child(bar.child(std::move(close)));
        }
        root.child(div().id(key_+"/body").w_full().h(0).grow().shrink(1).flex_col().child(render_workspace()));
        if(options_.show_closed_panels) {
            auto closed=div().id(key_+"/closed").w_full().h(options_.toolbar_height).shrink(0)
                .flex_row().gap(4).bg(options_.toolbar).text_color(options_.foreground);
            bool any=false;
            for(const auto& panel:state->panels()) if(!panel.open) {
                any=true;
                auto button=tool_button(key_+"/open/"+panel.id,"Open "+panel.title);
                button.on_click([state,operate,id=panel.id](const ClickEvent& click,EventContext& routing) {
                    if(click.button==MouseButton::left &&
                       operate([&] { return state->open_panel(id); },routing)) {
                        routing.prevent_default(); routing.stop_propagation();
                    }
                });
                closed.child(std::move(button));
            }
            if(any) root.child(std::move(closed));
        }
        return root;
    }

    // Built-in structure and controls receive stable IDs from the panel catalog.
    // User panel descendants provide their normal component metadata via fallback.
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(
        std::uint64_t base,ElementAccessibilityMetadataLookup fallback={}) const {
        constexpr auto span=128+DockWorkbenchState::capacity*12;
        if(!base || base>std::numeric_limits<std::uint64_t>::max()-span)
            throw std::invalid_argument("workbench accessibility IDs require available space");
        std::unordered_map<std::string,ElementAccessibilityMetadata> entries;
        const auto add=[&](std::string key,std::uint64_t id,AccessibilityRole role,std::string label,
                           bool focusable=false,bool selected=false) {
            ElementAccessibilityMetadata item;
            item.id=id; item.role=role; item.label=std::move(label);
            item.focusable=focusable; item.selected=selected;
            entries.emplace(std::move(key),std::move(item));
        };
        add(key_,base,AccessibilityRole::Group,"Workbench",true);
        add(key_+"/toolbar",base+1,AccessibilityRole::Group,"Panel commands");
        add(key_+"/body",base+2,AccessibilityRole::Group,"Workspace");
        add(key_+"/closed",base+3,AccessibilityRole::Group,"Closed panels");
        add(key_+"/close-active",base+4,AccessibilityRole::Button,"Close active panel",true);
        add(key_+"/close-active/label",base+5,AccessibilityRole::Label,"Close panel");
        for(std::size_t i=0;i<4;++i) {
            const auto region=static_cast<DockRegion>(i);
            const auto name=std::string(dock_region_name(region));
            add(key_+"/move/"+name,base+8+i*2,AccessibilityRole::Button,"Move panel "+name,true);
            add(key_+"/move/"+name+"/label",base+9+i*2,AccessibilityRole::Label,"Move "+name);
            const auto region_key=dock_region_id(key_,region);
            const auto region_base=base+64+i*4;
            add(region_key,region_base,AccessibilityRole::Group,name+" panels");
            add(region_key+"/tab-list",region_base+1,AccessibilityRole::TabList,name+" panels");
            add(region_key+"/empty",region_base+2,AccessibilityRole::Group,"Empty workspace");
            add(region_key+"/empty-label",region_base+3,AccessibilityRole::Label,options_.tabs.empty_text);
        }
        const auto catalog=state_->panels();
        for(std::size_t i=0;i<catalog.size();++i) {
            const auto& panel=catalog[i];
            const auto panel_base=base+128+i*12;
            const auto content=dock_panel_element_id(key_,panel.id);
            add(content,panel_base,AccessibilityRole::Group,panel.title);
            add(content+"/content",panel_base+1,AccessibilityRole::Group,panel.title);
            const auto close=dock_panel_close_id(key_,panel.id);
            add(close,panel_base+2,AccessibilityRole::Button,"Close "+panel.title,true);
            add(close+"/label",panel_base+3,AccessibilityRole::Label,"Close");
            if(panel.open) {
                const auto header=dock_panel_tab_id(key_,*state_,panel.id);
                add(header,panel_base+4,AccessibilityRole::Tab,panel.title,true,
                    state_->tabs(panel.region).active()==panel.tab);
                add(header+"/label",panel_base+5,AccessibilityRole::Label,panel.title);
                add(tab_view_panel_id(dock_region_id(key_,panel.region),panel.tab),
                    panel_base+6,AccessibilityRole::TabPanel,panel.title);
            }
            add(key_+"/open/"+panel.id,panel_base+7,AccessibilityRole::Button,"Open "+panel.title,true);
            add(key_+"/open/"+panel.id+"/label",panel_base+8,AccessibilityRole::Label,"Open "+panel.title);
        }
        auto lookup=[entries=std::move(entries),fallback=std::move(fallback)](const Element& element)
            ->std::optional<ElementAccessibilityMetadata> {
            const auto found=entries.find(element.id());
            if(found!=entries.end()) {
                auto info=found->second;
                if(element.kind()==Element::Kind::text && info.role==AccessibilityRole::Group) {
                    info.role=AccessibilityRole::Label; info.label=element.text_value();
                }
                return info;
            }
            return fallback?fallback(element):std::nullopt;
        };
        ElementAccessibilityMetadataLookup result=std::move(lookup);
        for(std::size_t index=0;index<3;++index) {
            const auto split=static_cast<DockSplit>(index);
            result=SplitViewElement(dock_split_id(key_,split),state_->splits_[index],options_.split)
                .accessibility(base+32+index*8,std::move(result));
        }
        return result;
    }

private:
    [[nodiscard]] Element tool_button(std::string key,std::string label) const {
        return div().id(key).flex_row().items_center().px(8).shrink(0).h_full().focusable()
            .bg(options_.button).hover(PaintStyle{}.bg(options_.hover))
            .focused_style(PaintStyle{}.border_color(options_.split.focus)).border(1,options_.toolbar)
            .child(text(std::move(label)).id(key+"/label"));
    }
    [[nodiscard]] Element render_region(DockRegion region) const {
        const auto state=state_; const auto listener=listener_;
        auto options=options_.tabs;
        options.accessible_label=std::string(dock_region_name(region))+" panels";
        auto tabs=TabViewElement(dock_region_id(key_,region),state->regions_[dock_region_index(region)],options);
        tabs.on_tab_activated([state,listener,region](const TabSelectionChanged& change,EventContext& routing) {
            state->selected(region,change.selected);
            if(listener) listener(state->last_change(),routing);
        });
        tabs.tab_accessory([state,listener,key=key_,region,options=options_](Tabs::Id tab)->std::optional<Element> {
            const auto id=state->panel_id(region,tab);
            const auto panel=state->panel(id);
            if(!panel || !panel->closable) return {};
            const auto close=dock_panel_close_id(key,id);
            auto button=div().id(close).w(22).h(22).shrink(0).focusable().items_center().justify_center()
                .hover(PaintStyle{}.bg(options.hover))
                .child(text("\u00d7").id(close+"/label"));
            button.on_click([state,listener,id](const ClickEvent& click,EventContext& routing) {
                if(click.button!=MouseButton::left || !state->close_panel(id)) return;
                if(listener) listener(state->last_change(),routing);
                routing.prevent_default(); routing.stop_propagation();
            });
            // Keep arrow/Enter handling on the close control out of the tab's
            // navigation listener; normal Enter/Space still activates its click.
            button.on_input([](const InputEvent& event,EventContext& routing) {
                if(std::holds_alternative<KeyEvent>(event)) routing.stop_propagation();
            });
            return button;
        });
        const auto id=state->active_panel(region);
        if(!id.empty()) {
            const auto renderer=state->find(id)->panel.content;
            const auto panel_key=dock_panel_element_id(key_,id);
            const auto weak=std::weak_ptr<DockWorkbenchState>(state);
            DockPanelContext context([weak,listener,id](std::string focus) {
                const auto owner=weak.lock();
                if(!owner || !owner->content_changed(id,std::move(focus))) return;
                EventContext routing;
                if(listener) listener(owner->last_change(),routing);
            });
            tabs.active_content([state,listener,id,region,panel_key,renderer,context] {
                auto content=renderer(context);
                if(content.id().empty()) content.id(panel_key+"/content");
                auto host=div().id(panel_key).w_full().h(0).grow().flex_col().child(std::move(content));
                host.capture_input([state,listener,id,region](const InputEvent& input,EventContext& routing) {
                    bool activate=std::holds_alternative<TextEvent>(input);
                    if(const auto* key=std::get_if<KeyEvent>(&input)) activate=key->pressed;
                    if(const auto* pointer=std::get_if<PointerEvent>(&input))
                        activate=pointer->kind==PointerEvent::Kind::down && pointer->button==MouseButton::left;
                    if(activate && state->active_panel()!=id) {
                        const auto panel=state->panel(id);
                        if(panel && panel->open) {
                            state->selected(region,panel->tab,false);
                            if(listener) listener(state->last_change(),routing);
                        }
                    }
                });
                return host;
            });
        }
        return tabs.render();
    }
    [[nodiscard]] Element render_split(DockSplit split,Element first,Element second) const {
        const auto state=state_; const auto listener=listener_;
        auto component=SplitViewElement(dock_split_id(key_,split),state->splits_[static_cast<std::size_t>(split)],
                                        options_.split);
        component.first_content([first=std::move(first)] { return first; });
        component.second_content([second=std::move(second)] { return second; });
        component.on_changed([state,listener](const SplitViewChanged& change,EventContext& routing) {
            state->split_changed(change);
            if(listener) listener(state->last_change(),routing);
        });
        return component.render();
    }
    [[nodiscard]] Element render_workspace() const {
        auto central=render_region(DockRegion::center);
        if(state_->region_visible(DockRegion::bottom))
            central=render_split(DockSplit::bottom,std::move(central),render_region(DockRegion::bottom));
        if(state_->region_visible(DockRegion::right))
            central=render_split(DockSplit::right,std::move(central),render_region(DockRegion::right));
        if(state_->region_visible(DockRegion::left))
            central=render_split(DockSplit::left,render_region(DockRegion::left),std::move(central));
        return central;
    }
    std::string key_;
    std::shared_ptr<DockWorkbenchState> state_;
    DockWorkbenchStyle options_;
    ChangeListener listener_;
};

class DockWorkbench : public Styled<DockWorkbench> {
public:
    DockWorkbench(std::string key,std::shared_ptr<DockWorkbenchState> state,DockWorkbenchStyle options={})
        :key_(std::move(key)),state_(std::move(state)),options_(std::move(options)) {
        (void)DockWorkbenchElement(key_,state_,options_);
        style_.width=percent(100); style_.height=percent(100);
    }
    [[nodiscard]] const std::string& key() const noexcept { return key_; }
    [[nodiscard]] const std::shared_ptr<DockWorkbenchState>& state() const noexcept { return state_; }
    [[nodiscard]] Element render(Context<DockWorkbench>& context) {
        auto component=DockWorkbenchElement(key_,state_,options_);
        component.style(style_);
        component.on_changed(context.listener(
            [](DockWorkbench& self,const DockWorkbenchChanged& event,Context<DockWorkbench>& cx) {
                if(!event.focus_target.empty()) cx.request_focus(event.focus_target);
                else if(event.focus_active) {
                    const auto target=dock_panel_tab_id(self.key_,*self.state_,self.state_->active_panel());
                    cx.request_focus(target.empty()?self.key_:target);
                }
                cx.notify();
            }));
        return component.render();
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(
        std::uint64_t base,ElementAccessibilityMetadataLookup fallback={}) const {
        return DockWorkbenchElement(key_,state_,options_).accessibility(base,std::move(fallback));
    }
private:
    std::string key_;
    std::shared_ptr<DockWorkbenchState> state_;
    DockWorkbenchStyle options_;
};

[[nodiscard]] inline Element dock_workbench_element(
    std::string key,std::shared_ptr<DockWorkbenchState> state,DockWorkbenchStyle options={}) {
    return DockWorkbenchElement(std::move(key),std::move(state),std::move(options)).render();
}

} // namespace cx::gpui
