#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace cx::gpui {

enum class DockRegion { left, center, right, bottom };
enum class DockSplit { left, right, bottom };

[[nodiscard]] inline constexpr std::size_t dock_region_index(DockRegion region) noexcept {
    return static_cast<std::size_t>(region);
}
[[nodiscard]] inline constexpr std::string_view dock_region_name(DockRegion region) noexcept {
    switch(region) {
    case DockRegion::left: return "left";
    case DockRegion::center: return "center";
    case DockRegion::right: return "right";
    case DockRegion::bottom: return "bottom";
    }
    return {};
}
[[nodiscard]] inline constexpr std::string_view dock_split_name(DockSplit split) noexcept {
    switch(split) {
    case DockSplit::left: return "left";
    case DockSplit::right: return "right";
    case DockSplit::bottom: return "bottom";
    }
    return {};
}
[[nodiscard]] inline bool dock_panel_id_valid(std::string_view id) noexcept {
    if(id.empty() || id.size()>128) return false;
    const auto letter=[](char c) { return (c>='a' && c<='z') || (c>='A' && c<='Z') || c=='_'; };
    if(!letter(id.front())) return false;
    for(const auto c:id) if(!letter(c) && !(c>='0' && c<='9') && c!='.' && c!='-') return false;
    return true;
}

struct DockPanelPlacement {
    std::string id;
    bool pinned{};
};
struct DockRegionLayout {
    DockRegion region{};
    std::vector<DockPanelPlacement> panels;
    std::optional<std::string> active;
};
struct DockClosedPanelLayout {
    std::string id;
    DockRegion region{DockRegion::center};
    bool pinned{};
};
struct DockSplitLayout {
    DockSplit split{};
    float first_extent{240},first_min{80},second_min{80},divider_width{6};
};

// This snapshot owns only application panel IDs and geometry. Render closures,
// file paths, transient pointer capture and platform windows are not persisted.
struct DockLayoutSnapshot {
    static constexpr std::size_t panel_limit=256;
    std::uint32_t version{1};
    std::array<DockRegionLayout,4> regions{{
        {DockRegion::left,{},{}},{DockRegion::center,{},{}},
        {DockRegion::right,{},{}},{DockRegion::bottom,{},{}}}};
    std::array<DockSplitLayout,3> splits{{
        {DockSplit::left,220,100,200,6},{DockSplit::right,640,160,100,6},
        {DockSplit::bottom,420,100,60,6}}};
    std::vector<DockClosedPanelLayout> closed;
    std::optional<std::string> active_panel;
};

struct DockLayoutParseResult {
    std::optional<DockLayoutSnapshot> layout;
    std::string error;
    [[nodiscard]] explicit operator bool() const noexcept { return layout.has_value(); }
};

// Small versioned, locale-independent persistence format. Panel titles and
// renderers come from the registered application catalog on restore.
[[nodiscard]] inline std::string serialize_dock_layout(const DockLayoutSnapshot& layout) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out<<std::setprecision(std::numeric_limits<float>::max_digits10);
    out<<"CXGPUI-Dock "<<layout.version<<'\n';
    for(const auto& split:layout.splits)
        out<<"split "<<dock_split_name(split.split)<<' '<<split.first_extent<<' '
           <<split.first_min<<' '<<split.second_min<<' '<<split.divider_width<<'\n';
    for(const auto& region:layout.regions) {
        out<<"region "<<dock_region_name(region.region)<<' '<<region.active.value_or("-")
           <<' '<<region.panels.size()<<'\n';
        for(const auto& panel:region.panels) out<<"tab "<<panel.id<<' '<<panel.pinned<<'\n';
    }
    out<<"closed "<<layout.closed.size()<<'\n';
    for(const auto& panel:layout.closed)
        out<<"panel "<<panel.id<<' '<<dock_region_name(panel.region)<<' '<<panel.pinned<<'\n';
    out<<"active "<<layout.active_panel.value_or("-")<<"\nend\n";
    return out.str();
}

[[nodiscard]] inline DockLayoutParseResult parse_dock_layout(std::string_view text) {
    const auto fail=[](std::string message) { return DockLayoutParseResult{{},std::move(message)}; };
    if(text.size()>64*1024) return fail("dock layout exceeds 64 KiB");
    std::istringstream input{std::string(text)};
    input.imbue(std::locale::classic());
    DockLayoutSnapshot result;
    std::string token,name;
    if(!(input>>token>>result.version) || token!="CXGPUI-Dock" || result.version!=1)
        return fail("expected CXGPUI-Dock version 1");
    const auto dimension=[](float value,bool positive=false) {
        return std::isfinite(value) && value>=0 && (!positive || value>0);
    };
    for(auto& split:result.splits) {
        if(!(input>>token>>name>>split.first_extent>>split.first_min>>split.second_min>>split.divider_width)
           || token!="split" || name!=dock_split_name(split.split) ||
           !dimension(split.first_extent) || !dimension(split.first_min) ||
           !dimension(split.second_min) || !dimension(split.divider_width,true))
            return fail("expected finite nonnegative split geometry in left/right/bottom order");
    }
    std::size_t total=0;
    for(auto& region:result.regions) {
        std::string active;
        std::size_t count{};
        if(!(input>>token>>name>>active>>count) || token!="region" ||
           name!=dock_region_name(region.region) || count>DockLayoutSnapshot::panel_limit-total)
            return fail("invalid region or panel count; expected left/center/right/bottom order");
        if(active!="-") {
            if(!dock_panel_id_valid(active)) return fail("invalid active panel ID");
            region.active=std::move(active);
        }
        for(std::size_t index=0;index<count;++index) {
            DockPanelPlacement panel;
            int pinned{};
            if(!(input>>token>>panel.id>>pinned) || token!="tab" || !dock_panel_id_valid(panel.id) ||
               (pinned!=0 && pinned!=1)) return fail("invalid tab record");
            panel.pinned=pinned!=0;
            region.panels.push_back(std::move(panel));
        }
        total+=count;
    }
    std::size_t closed{};
    if(!(input>>token>>closed) || token!="closed" || closed>DockLayoutSnapshot::panel_limit-total)
        return fail("invalid closed panel count");
    for(std::size_t index=0;index<closed;++index) {
        DockClosedPanelLayout panel;
        int pinned{};
        if(!(input>>token>>panel.id>>name>>pinned) || token!="panel" || !dock_panel_id_valid(panel.id) ||
           (pinned!=0 && pinned!=1)) return fail("invalid closed panel record");
        bool found=false;
        for(std::size_t region=0;region<4;++region)
            if(name==dock_region_name(static_cast<DockRegion>(region))) {
                panel.region=static_cast<DockRegion>(region); found=true; break;
            }
        if(!found) return fail("invalid closed panel region");
        panel.pinned=pinned!=0;
        result.closed.push_back(std::move(panel));
    }
    if(!(input>>token>>name) || token!="active" || (name!="-" && !dock_panel_id_valid(name)))
        return fail("invalid workbench active panel");
    if(name!="-") result.active_panel=std::move(name);
    if(!(input>>token) || token!="end" || (input>>name))
        return fail("expected end of dock layout");
    return {std::move(result),{}};
}

} // namespace cx::gpui
