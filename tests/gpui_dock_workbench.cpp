#include "../support/cx/gpui/dock_workbench_element.hpp"
#include "../support/cx/gpui/text_editor_element.hpp"

#include <cassert>
#include <cmath>
#include <memory>
#include <string>

using namespace cx::gpui;

namespace {
void draw(View<DockWorkbench>& view,Scene& scene) {
    for(unsigned frame=0;frame<16;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,{0,0,1100,760},error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "nested workbench layout did not settle");
}
void click(View<DockWorkbench>& view,std::string_view id) {
    const auto bounds=view.tree()->clipped_bounds(id);
    assert(bounds && bounds->width>0 && bounds->height>0);
    const Point point{bounds->x+bounds->width/2,bounds->y+bounds->height/2};
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,point,MouseButton::left});
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::up,point,MouseButton::left}).handled);
}
std::shared_ptr<DockWorkbenchState> workspace() {
    auto state=std::make_shared<DockWorkbenchState>();
    assert(state->register_panel(DockPanel("files","Files",text("Source files"),false,true),DockRegion::left));
    assert(state->register_panel(DockPanel("editor.main","main.cpp",text("int main() {}")),DockRegion::center));
    assert(state->register_panel(DockPanel("editor.notes","Notes",text("Owned notes")),DockRegion::center));
    assert(state->register_panel(DockPanel("debug.variables","Variables",text("x = 42")),DockRegion::right));
    assert(state->register_panel(DockPanel("debug.console","Console",text("Paused at main")),DockRegion::bottom));
    assert(state->activate_panel("editor.main"));
    return state;
}

void real_scene_uses_tabs_splitters_and_owned_panel_identity() {
    auto state=workspace();
    View<DockWorkbench> view(DockWorkbench("ide",state));
    Scene scene; draw(view,scene);
    for(const auto region:{DockRegion::left,DockRegion::center,DockRegion::right,DockRegion::bottom})
        assert(view.tree()->bounds(dock_region_id("ide",region)));
    for(const auto split:{DockSplit::left,DockSplit::right,DockSplit::bottom})
        assert(view.tree()->bounds(split_view_divider_id(dock_split_id("ide",split))));
    const auto stable=dock_panel_element_id("ide","editor.main");
    assert(view.tree()->bounds(stable) && !view.tree()->bounds(dock_panel_element_id("ide","editor.notes")));
    click(view,dock_panel_tab_id("ide",*state,"editor.notes"));
    draw(view,scene);
    assert(state->active_panel()=="editor.notes");
    assert(!view.tree()->bounds(stable) && view.tree()->bounds(dock_panel_element_id("ide","editor.notes")));
    assert(view.focus(dock_panel_tab_id("ide",*state,"editor.notes")));
    assert(view.dispatch(KeyEvent{Key::left,true}).handled);
    draw(view,scene);
    assert(state->active_panel()=="editor.main" && view.tree()->bounds(stable));
    assert(view.dispatch_action(Action::of(DockMovePanel{"editor.main",DockRegion::bottom,{}})).handled);
    draw(view,scene);
    assert(state->panel("editor.main")->region==DockRegion::bottom);
    assert(view.tree()->bounds(stable));
    assert(view.tree()->focused_id()==dock_panel_tab_id("ide",*state,"editor.main"));
    // Clicking the already selected tab in another region changes the globally
    // active panel even though that region's native active tab did not change.
    click(view,dock_panel_tab_id("ide",*state,"files"));
    draw(view,scene);
    assert(state->active_panel()=="files");
    assert(!view.dispatch_action(Action::of(DockClosePanel{"files"})).handled);
    assert(!state->register_panel(DockPanel("files","Duplicate",text("No")),DockRegion::left));
}

void close_reopen_toolbar_and_move_actions_consume_the_live_catalog() {
    auto state=workspace();
    View<DockWorkbench> view(DockWorkbench("ide",state));
    Scene scene; draw(view,scene);
    click(view,dock_panel_close_id("ide","debug.variables"));
    draw(view,scene);
    assert(!state->panel("debug.variables")->open);
    assert(!view.tree()->bounds(dock_region_id("ide",DockRegion::right)));
    assert(!view.tree()->bounds(dock_split_id("ide",DockSplit::right)));
    assert(view.tree()->bounds("ide/open/debug.variables"));
    click(view,"ide/open/debug.variables");
    draw(view,scene);
    assert(state->panel("debug.variables")->open && state->active_panel()=="debug.variables");
    click(view,"ide/move/bottom");
    draw(view,scene);
    assert(state->panel("debug.variables")->region==DockRegion::bottom);
    assert(!view.tree()->bounds(dock_region_id("ide",DockRegion::right)));
    assert(view.dispatch_action(Action::of(DockClosePanel{})).handled);
    draw(view,scene);
    assert(!state->panel("debug.variables")->open);
    assert(view.dispatch_action(Action::of(DockOpenPanel{"debug.variables",DockRegion::right})).handled);
    draw(view,scene);
    assert(state->active_panel()=="debug.variables" && state->panel("debug.variables")->region==DockRegion::right);
    assert(state->pin_panel("editor.notes",true));
    assert(state->tabs(DockRegion::center).tabs().entries().front().title=="Notes");
    assert(state->reorder_panel("editor.main",0));
}

void native_divider_pointer_and_keyboard_changes_reach_persistent_geometry() {
    auto state=workspace();
    View<DockWorkbench> view(DockWorkbench("ide",state));
    Scene scene; draw(view,scene);
    const auto divider_id=split_view_divider_id(dock_split_id("ide",DockSplit::left));
    const auto before=state->split(DockSplit::left).extent();
    const auto divider=view.tree()->bounds(divider_id);
    assert(divider);
    const Point grip{divider->x+divider->width/2,divider->y+80};
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,grip,MouseButton::left});
    assert(view.tree()->interaction().explicit_pointer_capture);
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::move,{grip.x+32,grip.y}}).handled);
    draw(view,scene);
    assert(view.tree()->interaction().explicit_pointer_capture);
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::up,{grip.x+32,grip.y},MouseButton::left}).handled);
    draw(view,scene);
    assert(std::fabs(state->split(DockSplit::left).extent()-before-32)<0.01f);
    assert(view.focus(divider_id));
    assert(view.dispatch(KeyEvent{Key::right,true}).handled);
    draw(view,scene);
    assert(std::fabs(state->snapshot().splits[0].first_extent-before-40)<0.01f);
    // Workbench visibility is controlled by open panels; Enter does not collapse
    // the central editor through a generic SplitView's first-pane shortcut.
    (void)view.dispatch(KeyEvent{Key::enter,true});
    assert(!state->split(DockSplit::left).model().first_collapsed);
}

void owning_snapshot_round_trip_restores_order_active_closed_and_geometry() {
    auto state=workspace();
    assert(state->move_panel("debug.variables",DockRegion::bottom));
    assert(state->pin_panel("debug.console",true));
    assert(state->close_panel("editor.notes"));
    assert(state->set_split_extent(DockSplit::left,276));
    const auto snapshot=state->snapshot();
    const auto persisted=serialize_dock_layout(snapshot);
    assert(state->open_panel("editor.notes",DockRegion::right));
    assert(state->move_panel("debug.variables",DockRegion::center));
    assert(state->set_split_extent(DockSplit::left,120));
    assert(snapshot.closed.size()==1 && snapshot.closed.front().id=="editor.notes");
    auto parsed=parse_dock_layout(persisted);
    assert(parsed && parsed.error.empty());
    std::string error;
    assert(state->restore(*parsed.layout,error) && error.empty());
    assert(serialize_dock_layout(state->snapshot())==persisted);
    assert(state->panel("debug.variables")->region==DockRegion::bottom);
    assert(!state->panel("editor.notes")->open);
    assert(state->active_panel()=="debug.variables");
    assert(state->tabs(DockRegion::bottom).tabs().entries().front().title=="Console");
    assert(std::fabs(state->split(DockSplit::left).extent()-276)<0.01f);
    View<DockWorkbench> view(DockWorkbench("restored",state));
    Scene scene; draw(view,scene);
    assert(view.tree()->bounds(dock_panel_element_id("restored","debug.variables")));
    assert(!view.tree()->bounds(dock_region_id("restored",DockRegion::right)));
}

void rejected_layout_does_not_partially_move_or_close_live_panels() {
    auto state=workspace();
    const auto original=serialize_dock_layout(state->snapshot());
    std::string error;
    auto bad=state->snapshot();
    bad.regions[3].panels.push_back({"unknown.plugin",false});
    assert(!state->restore(bad,error) && !error.empty());
    assert(serialize_dock_layout(state->snapshot())==original);
    bad=state->snapshot();
    bad.regions[1].panels.push_back({"files",false});
    assert(!state->restore(bad,error));
    assert(serialize_dock_layout(state->snapshot())==original);
    bad=state->snapshot();
    bad.regions[0].panels.clear(); bad.regions[0].active.reset();
    bad.closed.push_back({"files",DockRegion::left,true});
    assert(!state->restore(bad,error));
    assert(serialize_dock_layout(state->snapshot())==original);
    bad=state->snapshot(); bad.regions[1].active="debug.console";
    assert(!state->restore(bad,error));
    assert(!state->restore("CXGPUI-Dock 99",error));
    assert(!parse_dock_layout(std::string(65537,'x')));
    assert(!parse_dock_layout(original+"trailing"));
    assert(serialize_dock_layout(state->snapshot())==original);
}

void editor_uses_real_parent_notify_and_survives_closed_and_moved_panels() {
    auto state=std::make_shared<DockWorkbenchState>();
    auto editor=std::make_shared<TextEditorState>(301);
    (void)editor->set_text("int value = 4;\n");
    (void)editor->set_selection(0,0);
    std::weak_ptr<TextEditorState> owned=editor;
    DockPanelContext latest_context;
    assert(state->register_panel(DockPanel("editor","main.cpp",
        [editor,&latest_context](const DockPanelContext& context) {
            latest_context=context;
            auto component=TextEditorElement("source",editor,"Source code");
            component.on_changed([context](const TextEditorChanged&,EventContext&) { context.notify(); });
            return component.render();
        }),DockRegion::center));
    assert(state->register_panel(DockPanel("console","Console",text("Output")),DockRegion::bottom));
    editor.reset();
    {
        View<DockWorkbench> view(DockWorkbench("ide",state));
        Scene scene; draw(view,scene);
        assert(view.focus(text_editor_input_id("source")));
        assert(view.dispatch(TextEvent{"// edit\n"}).handled && view.needs_frame());
        draw(view,scene);
        assert(owned.lock()->text().starts_with("// edit\n"));
        assert(state->active_panel()=="editor");
        assert(view.dispatch_action(Action::of(DockMovePanel{"editor",DockRegion::right,{}})).handled);
        draw(view,scene);
        assert(view.tree()->bounds(text_editor_input_id("source")));
        latest_context.request_focus(text_editor_input_id("source"));
        draw(view,scene);
        assert(view.tree()->focused_id()==text_editor_input_id("source"));
        assert(view.dispatch_action(Action::of(DockClosePanel{"editor"})).handled);
        draw(view,scene);
        assert(!owned.expired() && !view.tree()->bounds("source"));
        const auto revision=state->revision();
        latest_context.notify(); // Closed panel callbacks do not revive or redraw it.
        assert(state->revision()==revision);
        assert(view.dispatch_action(Action::of(DockOpenPanel{"editor",{}})).handled);
        draw(view,scene);
        assert(owned.lock()->text().starts_with("// edit\n"));
        assert(view.tree()->bounds("source"));
    }
    std::weak_ptr<DockWorkbenchState> weak=state;
    state.reset();
    assert(weak.expired() && owned.expired());
    latest_context.notify(); // Saved context owns neither the catalog nor View.
}

void accessibility_uses_real_tabs_close_controls_and_splitter_actions() {
    auto state=workspace();
    DockWorkbenchElement component("ax",state);
    auto root=component.render();
    ElementTree tree(root); tree.arrange({0,0,1100,760});
    Scene scene; std::string error;
    assert(tree.paint(scene,error));
    // Paint uses existing SplitView layout feedback; use a fresh actual tree
    // after the stored geometry has been consumed.
    root=component.render();
    ElementTree laid_out(root); laid_out.arrange({0,0,1100,760});
    auto snapshot=build_element_accessibility(root,laid_out,component.accessibility(100));
    const auto find_route=[&](std::string_view id) {
        for(const auto& [number,route]:snapshot.routes) if(route.element_id==id) return number;
        return std::uint64_t{};
    };
    const auto tab=find_route(dock_panel_tab_id("ax",*state,"editor.main"));
    assert(tab && snapshot.tree.find(tab)->role==AccessibilityRole::Tab);
    const auto close=find_route(dock_panel_close_id("ax","debug.variables"));
    assert(close && snapshot.tree.find(close)->role==AccessibilityRole::Button);
    assert(std::holds_alternative<std::monostate>(
        dispatch_element_accessibility_action(laid_out,snapshot,AccessibilityActivate{close})));
    assert(!state->panel("debug.variables")->open);
    const auto divider=find_route(split_view_divider_id(dock_split_id("ax",DockSplit::left)));
    assert(divider && snapshot.tree.find(divider)->role==AccessibilityRole::Splitter);
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        laid_out,snapshot,AccessibilityValueChange{divider,"250"},split_view_accessibility_action)));
    assert(std::fabs(state->split(DockSplit::left).extent()-250)<0.01f);
}
}

int main() {
    real_scene_uses_tabs_splitters_and_owned_panel_identity();
    close_reopen_toolbar_and_move_actions_consume_the_live_catalog();
    native_divider_pointer_and_keyboard_changes_reach_persistent_geometry();
    owning_snapshot_round_trip_restores_order_active_closed_and_geometry();
    rejected_layout_does_not_partially_move_or_close_live_panels();
    editor_uses_real_parent_notify_and_survives_closed_and_moved_panels();
    accessibility_uses_real_tabs_close_controls_and_splitter_actions();
}
