#pragma once

#include "dock_layout.hpp"
#include "split_view_element.hpp"
#include "tab_view_element.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cx::gpui {

// A child panel can notify the containing View without owning that View or the
// workbench. The callback is scoped to a registered, currently open panel.
class DockPanelContext {
public:
    DockPanelContext()=default;
    explicit DockPanelContext(std::function<void(std::string)> notify):notify_(std::move(notify)) {}
    void notify() const { if(notify_) notify_({}); }
    void request_focus(std::string element_id) const { if(notify_) notify_(std::move(element_id)); }
private:
    std::function<void(std::string)> notify_;
};

struct DockPanel {
    using Content=std::function<Element(const DockPanelContext&)>;
    std::string id,title;
    Content content;
    bool closable{true},pinned{};

    DockPanel(std::string id,std::string title,Content content,bool closable=true,bool pinned=false)
        :id(std::move(id)),title(std::move(title)),content(std::move(content)),closable(closable),pinned(pinned) {
        if(!dock_panel_id_valid(this->id) || !this->content)
            throw std::invalid_argument("dock panel requires a stable ID and content renderer");
    }
    DockPanel(std::string id,std::string title,Element content,bool closable=true,bool pinned=false)
        :DockPanel(std::move(id),std::move(title),
            [content=std::move(content)](const DockPanelContext&) { return content; },closable,pinned) {}
    template<class T,class Function> requires std::invocable<Function&,T&,const DockPanelContext&>
    [[nodiscard]] static DockPanel own_view(std::string id,std::string title,std::shared_ptr<T> model,
                                          Function render,bool closable=true,bool pinned=false) {
        if(!model) throw std::invalid_argument("dock panel content model is required");
        return DockPanel(std::move(id),std::move(title),
            [model=std::move(model),render=std::move(render)](const DockPanelContext& context) mutable -> Element {
                return std::invoke(render,*model,context);
            },closable,pinned);
    }
};

struct DockPanelInfo {
    std::string id,title;
    DockRegion region{DockRegion::center};
    bool open{},closable{true},pinned{};
    Tabs::Id tab{};
};
struct DockWorkbenchChanged {
    enum class Kind { registered,opened,closed,moved,selected,reordered,pinned,resized,layout,restored,content };
    Kind kind{};
    std::string panel;
    DockRegion region{DockRegion::center};
    bool focus_active{};
    std::string focus_target;
};

class DockWorkbenchElement;

// Four IDE regions composed from the existing two-pane and tab models. The
// catalog retains every renderer while its panel is closed or inactive.
class DockWorkbenchState {
public:
    using Observer=std::function<void(const DockWorkbenchChanged&)>;
    static constexpr std::size_t capacity=DockLayoutSnapshot::panel_limit;
    DockWorkbenchState() {
        for(auto& region:regions_) region=std::make_shared<TabViewState>();
        const DockLayoutSnapshot defaults;
        for(const auto& split:defaults.splits)
            splits_[static_cast<std::size_t>(split.split)]=make_split(split);
    }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const DockWorkbenchChanged& last_change() const noexcept { return event_; }
    [[nodiscard]] const std::string& active_panel() const noexcept { return active_; }
    [[nodiscard]] const TabViewState& tabs(DockRegion region) const { return *regions_.at(region_index(region)); }
    [[nodiscard]] const SplitViewState& split(DockSplit split) const { return *splits_.at(split_index(split)); }
    [[nodiscard]] std::size_t size() const noexcept { return panels_.size(); }
    [[nodiscard]] bool region_visible(DockRegion region) const {
        return region==DockRegion::center || !tabs(region).empty();
    }
    [[nodiscard]] std::optional<DockPanelInfo> panel(std::string_view id) const {
        const auto* record=find(id);
        if(!record) return {};
        return info(*record);
    }
    [[nodiscard]] std::vector<DockPanelInfo> panels() const {
        std::vector<DockPanelInfo> result;
        result.reserve(panels_.size());
        for(const auto& panel:panels_) result.push_back(info(panel));
        return result;
    }
    [[nodiscard]] std::string panel_id(DockRegion region,Tabs::Id tab) const {
        for(const auto& panel:panels_)
            if(panel.open && panel.region==region && panel.tab==tab) return panel.panel.id;
        return {};
    }
    [[nodiscard]] std::string active_panel(DockRegion region) const {
        return panel_id(region,tabs(region).active());
    }
    bool register_panel(DockPanel panel,DockRegion region=DockRegion::center,bool open=true) {
        if(!valid_region(region) || panels_.size()>=capacity || find(panel.id) || (!open && !panel.closable))
            return false;
        const auto id=panel.id;
        const bool pinned=panel.pinned;
        panels_.push_back({std::move(panel),region,region,false,pinned,0});
        if(open && !open_panel(id,region)) {
            panels_.pop_back(); return false;
        }
        if(!open) emit({DockWorkbenchChanged::Kind::registered,id,region});
        return true;
    }
    bool open_panel(std::string_view id,std::optional<DockRegion> destination={}) {
        auto* record=find(id);
        if(!record || (destination && !valid_region(*destination))) return false;
        if(record->open) {
            if(destination && record->region!=*destination) return move_panel(id,*destination);
            return activate_panel(id);
        }
        const auto target=destination.value_or(record->region);
        const auto tab=open_tab(*regions_[region_index(target)],*record);
        if(!tab) return false;
        record->region=target; record->tab=tab; record->open=true;
        active_=record->panel.id;
        emit({DockWorkbenchChanged::Kind::opened,active_,target,true});
        return true;
    }
    bool close_panel(std::string_view id) {
        auto* record=find(id);
        if(!record || !record->open || !record->panel.closable) return false;
        const auto owned_id=record->panel.id;
        const auto region=record->region;
        const bool focused=active_==owned_id;
        if(!regions_[region_index(region)]->close(record->tab)) return false;
        record->open=false; record->tab=0;
        if(focused) select_survivor(region);
        emit({DockWorkbenchChanged::Kind::closed,owned_id,region,focused});
        return true;
    }
    bool activate_panel(std::string_view id) {
        auto* record=find(id);
        if(!record || !record->open) return false;
        const bool changed=active_!=record->panel.id || tabs(record->region).active()!=record->tab;
        if(!regions_[region_index(record->region)]->select(record->tab)) return false;
        active_=record->panel.id;
        if(changed) emit({DockWorkbenchChanged::Kind::selected,active_,record->region,true});
        return true;
    }
    // Index uses Tabs' existing pinned/unpinned group-relative semantics.
    bool move_panel(std::string_view id,DockRegion target,std::optional<std::size_t> index={}) {
        auto* record=find(id);
        if(!record || !record->open || !valid_region(target)) return false;
        if(record->region==target) {
            if(index && !reorder_panel(id,*index)) return false;
            return activate_panel(id);
        }
        const auto tab=open_tab(*regions_[region_index(target)],*record);
        if(!tab) return false;
        if(index) (void)regions_[region_index(target)]->reorder(tab,*index);
        const auto previous_region=record->region;
        if(!regions_[region_index(previous_region)]->close(record->tab)) {
            (void)regions_[region_index(target)]->close(tab); return false;
        }
        record->region=target; record->tab=tab;
        active_=record->panel.id;
        emit({DockWorkbenchChanged::Kind::moved,active_,target,true});
        return true;
    }
    bool reorder_panel(std::string_view id,std::size_t index) {
        auto* record=find(id);
        if(!record || !record->open ||
           !regions_[region_index(record->region)]->reorder(record->tab,index)) return false;
        emit({DockWorkbenchChanged::Kind::reordered,record->panel.id,record->region});
        return true;
    }
    bool pin_panel(std::string_view id,bool pinned) {
        auto* record=find(id);
        if(!record) return false;
        if(record->pinned==pinned) return true;
        if(record->open && !regions_[region_index(record->region)]->set_pinned(record->tab,pinned)) return false;
        record->pinned=pinned;
        emit({DockWorkbenchChanged::Kind::pinned,record->panel.id,record->region});
        return true;
    }
    bool set_split_extent(DockSplit split,float pixels) {
        if(!valid_split(split)) return false;
        auto& state=*splits_[split_index(split)];
        const auto before=state.revision();
        if(!state.set_extent(pixels)) return false;
        if(before!=state.revision()) emit({DockWorkbenchChanged::Kind::resized,{},DockRegion::center});
        return true;
    }
    [[nodiscard]] DockLayoutSnapshot snapshot() const {
        DockLayoutSnapshot result;
        for(auto& region:result.regions) {
            for(const auto& tab:tabs(region.region).tabs().entries())
                region.panels.push_back({panel_id(region.region,tab.id),tab.pinned});
            const auto active=active_panel(region.region);
            if(!active.empty()) region.active=active;
        }
        for(auto& split:result.splits) {
            const auto& model=this->split(split.split).model();
            split.first_extent=model.first_extent; split.first_min=model.first_min;
            split.second_min=model.second_min; split.divider_width=model.divider_width;
        }
        for(const auto& panel:panels_) if(!panel.open)
            result.closed.push_back({panel.panel.id,panel.region,panel.pinned});
        if(!active_.empty()) result.active_panel=active_;
        return result;
    }
    // Prepare complete replacement models before touching the live layout.
    // Unknown IDs require the application to register its panels first.
    bool restore(const DockLayoutSnapshot& layout,std::string& error) {
        error.clear();
        const auto fail=[&](std::string message) { error=std::move(message); return false; };
        if(layout.version!=1) return fail("unsupported dock layout version");
        std::array<std::shared_ptr<TabViewState>,4> regions;
        std::array<std::shared_ptr<SplitViewState>,3> splits;
        std::array<bool,4> seen_regions{};
        std::array<bool,3> seen_splits{};
        std::unordered_set<std::string> seen;
        auto records=panels_;
        for(auto& record:records) { record.open=false; record.tab=0; record.region=record.home; }
        for(const auto& region:layout.regions) {
            if(!valid_region(region.region) || seen_regions[region_index(region.region)])
                return fail("duplicate or invalid dock region");
            seen_regions[region_index(region.region)]=true;
            auto state=std::make_shared<TabViewState>();
            bool unpinned=false;
            for(const auto& placement:region.panels) {
                auto* record=find_in(records,placement.id);
                if(!record || !seen.insert(placement.id).second)
                    return fail("unknown or duplicate dock panel: "+placement.id);
                if(placement.pinned && unpinned) return fail("pinned panels must precede unpinned panels");
                unpinned=unpinned || !placement.pinned;
                record->pinned=placement.pinned;
                const auto tab=open_tab(*state,*record);
                if(!tab) return fail("dock region exceeds tab capacity");
                record->open=true; record->region=region.region; record->tab=tab;
            }
            if(region.active) {
                const auto* record=find_in(records,*region.active);
                if(!record || !record->open || record->region!=region.region ||
                   !state->select(record->tab)) return fail("active panel is not in its dock region");
            } else if(!state->empty()) return fail("nonempty dock region requires an active panel");
            regions[region_index(region.region)]=std::move(state);
        }
        for(const auto& closed:layout.closed) {
            auto* record=find_in(records,closed.id);
            if(!record || !valid_region(closed.region) || !seen.insert(closed.id).second)
                return fail("unknown or duplicate closed panel: "+closed.id);
            if(!record->panel.closable) return fail("layout cannot close fixed panel: "+closed.id);
            record->region=closed.region; record->pinned=closed.pinned;
        }
        for(const auto& record:records)
            if(!record.open && !record.panel.closable)
                return fail("layout omits fixed panel: "+record.panel.id);
        for(const auto& split:layout.splits) {
            if(!valid_split(split.split) || seen_splits[split_index(split.split)] ||
               !finite_dimension(split.first_extent) || !finite_dimension(split.first_min) ||
               !finite_dimension(split.second_min) || !finite_dimension(split.divider_width,true))
                return fail("invalid or duplicate dock split geometry");
            seen_splits[split_index(split.split)]=true;
            splits[split_index(split.split)]=make_split(split);
        }
        std::string active;
        if(layout.active_panel) {
            const auto* record=find_in(records,*layout.active_panel);
            if(!record || !record->open ||
               regions[region_index(record->region)]->active()!=record->tab)
                return fail("workbench active panel must be an active open tab");
            active=*layout.active_panel;
        } else {
            for(const auto& region:layout.regions) if(region.active) { active=*region.active; break; }
        }
        regions_=std::move(regions); splits_=std::move(splits); panels_=std::move(records);
        active_=std::move(active);
        emit({DockWorkbenchChanged::Kind::restored,active_,DockRegion::center,true});
        return true;
    }
    bool restore(std::string_view text,std::string& error) {
        auto parsed=parse_dock_layout(text);
        if(!parsed) { error=std::move(parsed.error); return false; }
        return restore(*parsed.layout,error);
    }
    void on_changed(Observer observer) { observer_=std::move(observer); }
    void on_repaint(std::function<void()> repaint) { repaint_=std::move(repaint); }

private:
    friend class DockWorkbenchElement;
    struct Record {
        DockPanel panel;
        DockRegion home,region;
        bool open{},pinned{};
        Tabs::Id tab{};
    };
    static bool valid_region(DockRegion region) noexcept { return dock_region_index(region)<4; }
    static bool valid_split(DockSplit split) noexcept { return static_cast<std::size_t>(split)<3; }
    static std::size_t region_index(DockRegion region) {
        if(!valid_region(region)) throw std::invalid_argument("invalid dock region");
        return dock_region_index(region);
    }
    static std::size_t split_index(DockSplit split) {
        if(!valid_split(split)) throw std::invalid_argument("invalid dock split");
        return static_cast<std::size_t>(split);
    }
    static bool finite_dimension(float value,bool positive=false) noexcept {
        return std::isfinite(value) && value>=0 && (!positive || value>0);
    }
    static std::shared_ptr<SplitViewState> make_split(const DockSplitLayout& config) {
        SplitView model;
        model.axis=config.split==DockSplit::bottom?Axis::vertical:Axis::horizontal;
        model.first_extent=config.first_extent; model.restore_extent=config.first_extent;
        model.first_min=config.first_min; model.second_min=config.second_min;
        model.divider_width=config.divider_width;
        return std::make_shared<SplitViewState>(SplitPane("Workspace"),SplitPane("Tools"),model);
    }
    static Tabs::Id open_tab(TabViewState& state,const Record& record) {
        // DockWorkbenchElement supplies the active panel's scoped renderer on
        // each frame. Keeping this neutral closure prevents an ownership cycle.
        return state.open(record.panel.title,[] { return div(); },record.pinned);
    }
    static DockPanelInfo info(const Record& record) {
        return {record.panel.id,record.panel.title,record.region,record.open,
                record.panel.closable,record.pinned,record.tab};
    }
    static Record* find_in(std::vector<Record>& records,std::string_view id) {
        const auto found=std::find_if(records.begin(),records.end(),[id](const Record& record) {
            return record.panel.id==id;
        });
        return found==records.end()?nullptr:&*found;
    }
    Record* find(std::string_view id) { return find_in(panels_,id); }
    const Record* find(std::string_view id) const {
        const auto found=std::find_if(panels_.begin(),panels_.end(),[id](const Record& record) {
            return record.panel.id==id;
        });
        return found==panels_.end()?nullptr:&*found;
    }
    void select_survivor(DockRegion preferred) {
        active_=active_panel(preferred);
        if(!active_.empty()) return;
        for(const auto region:{DockRegion::center,DockRegion::left,DockRegion::right,DockRegion::bottom}) {
            active_=active_panel(region); if(!active_.empty()) return;
        }
    }
    void selected(DockRegion region,Tabs::Id tab,bool focus=true) {
        const auto id=panel_id(region,tab);
        if(id.empty()) return;
        active_=id;
        emit({DockWorkbenchChanged::Kind::selected,id,region,focus});
    }
    void split_changed(const SplitViewChanged& changed) {
        const auto kind=changed.kind==SplitViewChanged::Kind::layout?
            DockWorkbenchChanged::Kind::layout:DockWorkbenchChanged::Kind::resized;
        emit({kind,{},DockRegion::center});
    }
    bool content_changed(std::string_view id,std::string focus) {
        auto* record=find(id);
        if(!record || !record->open) return false;
        if(!focus.empty()) {
            (void)regions_[region_index(record->region)]->select(record->tab);
            active_=record->panel.id;
        }
        emit({DockWorkbenchChanged::Kind::content,record->panel.id,record->region,false,std::move(focus)});
        return true;
    }
    void emit(DockWorkbenchChanged event) {
        if(++revision_==0) ++revision_;
        event_=std::move(event);
        const auto value=event_; const auto observer=observer_; const auto repaint=repaint_;
        if(observer) observer(value);
        if(repaint) repaint();
    }
    std::array<std::shared_ptr<TabViewState>,4> regions_;
    std::array<std::shared_ptr<SplitViewState>,3> splits_;
    std::vector<Record> panels_;
    std::string active_;
    std::uint64_t revision_{1};
    DockWorkbenchChanged event_;
    Observer observer_;
    std::function<void()> repaint_;
};

} // namespace cx::gpui
