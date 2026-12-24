#include "cxdbg_gpui_workbench.hpp"
#include "cx/gpui/platform_events.hpp"

#include <cassert>

using namespace cx::gpui;
using namespace cx::debug;
using namespace cx::debug::gpui_workbench;
namespace {
DebugMaterials materials() {
    DebugMaterials data;
    data.program=cx::Path("demo.exe"); data.status="parsed"; data.parsed=true;
    data.format="PE"; data.address_kind="rva";
    data.lines={{0x1000,4,"src/alpha.cpp","alpha",2,2},
                {0x2000,8,"../../unloaded.cpp","beta",1,{}},
                {0x3000,6,"src/alpha.cpp","alpha",4,{}}};
    data.issues=cx::Json::array({cx::Json{{"message","One range has no recorded column"}}});
    return data;
}
void draw(View<Workbench>& view,Scene& scene) {
    for(unsigned frame=0;frame<20;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,{0,0,1280,850},error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "debug workbench layout did not settle");
}
void click(View<Workbench>& view,std::string_view id) {
    const auto bounds=view.tree()->clipped_bounds(id);
    assert(bounds && bounds->width>0 && bounds->height>0);
    const Point point{bounds->x+bounds->width/2,bounds->y+bounds->height/2};
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,point,MouseButton::left});
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::up,point,MouseButton::left});
}
void real_materials_are_owned_and_keep_original_row_identity() {
    auto input=materials();
    auto state=WorkbenchState::create(input,"debug");
    input.lines.front().source="Changed";
    assert(state->materials().lines.front().source=="src/alpha.cpp");
    assert(state->lines()->model().rows().size()==3 && state->selected_id()==1);
    assert(state->issues()->model().rows().front().cells[1]=="One range has no recorded column");
    assert(state->filter_source("src/alpha.cpp"));
    assert(state->lines()->model().rows().size()==2);
    assert(state->lines()->model().rows()[0].id==1 && state->lines()->model().rows()[1].id==3);
    assert(state->select_line(3));
    assert(state->selected_line()->offset==0x3000 && state->selected_line()->line==4);
    assert(!state->select_line(2)); // The filtered-out original row is not a visible selection.
    assert(!state->filter_source("not-recorded.cpp"));
    state->clear_filter();
    assert(state->lines()->model().rows().size()==3);
    assert(state->filter_source("../../unloaded.cpp") && state->selected_line()->source=="../../unloaded.cpp");
    assert(state->preview()->text().starts_with("Source not loaded:"));
    std::string error;
    assert(!state->show_source(error) && !error.empty());
    assert(state->notifications()->items().size()==1);
    assert(!state->dock()->panel("source")->open);
}
void provided_source_uses_real_read_only_editor_and_recorded_line() {
    auto state=WorkbenchState::create(materials(),"debug");
    std::string error;
    assert(!state->provide_source("missing.cpp","No implicit path opening",error));
    assert(state->provide_source("src/alpha.cpp","a\r\nsecond\r\nthird\r\nfourth\r\n",error) && error.empty());
    assert(state->select_line(3));
    assert(state->show_source(error) && error.empty());
    assert(state->dock()->active_panel()=="source" && state->preview()->read_only());
    assert(state->preview()->text()=="a\nsecond\nthird\nfourth\n");
    const auto selected=state->preview()->selection();
    assert(state->preview()->text().substr(selected.begin,selected.size())=="fourth");
    assert(state->preview()->insert("No edit")==TextEditorResult::read_only);
    assert(!state->provide_source("src/alpha.cpp",std::string("\xff",1),error));
    assert(state->preview()->text()=="a\nsecond\nthird\nfourth\n");
    auto short_state=WorkbenchState::create(materials(),"short");
    assert(short_state->provide_source("src/alpha.cpp","one line",error));
    assert(short_state->select_line(3));
    assert(!short_state->show_source(error) && error=="Recorded line exceeds the loaded source");
}
void normal_view_source_selection_commands_and_layout_snapshots() {
    auto state=WorkbenchState::create(materials(),"debug");
    View<Workbench> view{Workbench(state)};
    view.bind_keys(key_bindings());
    Scene scene; draw(view,scene);
    assert(view.tree()->bounds(dock_region_id("debug/dock",DockRegion::left)));
    assert(view.tree()->bounds(data_table_row_id("debug/lines",1)));
    TreeNodeId source_id{};
    for(const auto& row:state->sources()->rows()) if(row.cells.front()=="src/alpha.cpp") source_id=row.id;
    assert(source_id);
    click(view,tree_table_row_id("debug/sources",source_id));
    draw(view,scene);
    assert(state->has_source_filter() && state->lines()->model().rows().size()==2);
    assert(view.dispatch_action(Action::of(SelectLine{3})).handled);
    draw(view,scene);
    assert(state->selected_id()==3 && view.tree()->focused_id()==data_table_row_id("debug/lines",3));
    view.update([](Workbench& model,Context<Workbench>& cx) {
        std::string error;
        assert(model.state()->provide_source("src/alpha.cpp","a\nsecond\nthird\nfourth\n",error));
        cx.notify();
    });
    draw(view,scene);
    assert(view.dispatch_action(Action::of(ShowSource{})).handled);
    draw(view,scene);
    assert(state->dock()->active_panel()=="source");
    assert(view.tree()->focused_id()==text_editor_input_id("debug/preview"));
    (void)view.dispatch(TextEvent{"ignored"});
    assert(state->preview()->text()=="a\nsecond\nthird\nfourth\n");
    assert(view.dispatch_action(Action::of(DockMovePanel{"properties",DockRegion::bottom,{}})).handled);
    draw(view,scene);
    const auto layout=serialize_dock_layout(state->dock()->snapshot());
    assert(view.dispatch_action(Action::of(DockClosePanel{"properties"})).handled);
    draw(view,scene);
    view.update([&](Workbench& model,Context<Workbench>& cx) {
        std::string error;
        assert(model.state()->dock()->restore(layout,error)); cx.notify();
    });
    draw(view,scene);
    assert(state->dock()->panel("properties")->open && state->dock()->panel("properties")->region==DockRegion::bottom);
    assert(view.dispatch_action(Action::of(gpui_material_view::ClearFilter{})).handled);
    draw(view,scene);
    assert(state->lines()->model().rows().size()==3);
    // Real navigation back to the program clears the source filter.
    assert(view.dispatch_action(Action::of(gpui_material_view::FilterRecordedSource{"src/alpha.cpp"})).handled);
    draw(view,scene);
    click(view,breadcrumb_item_id("debug/location",1));
    draw(view,scene);
    assert(!state->has_source_filter());
}
void complete_accessibility_snapshot_composes_actual_child_metadata() {
    auto state=WorkbenchState::create(materials(),"ax");
    View<Workbench> view{Workbench(state)};
    Scene scene; draw(view,scene);
    Element root;
    view.update([&](Workbench& model,Context<Workbench>& cx) { root=model.render(cx); });
    ElementTree tree(root); tree.arrange({0,0,1280,850});
    auto snapshot=build_element_accessibility(root,tree,view.model().accessibility(100));
    assert(snapshot.tree.find(100)->label=="CXDBG demo.exe");
    bool line_cell=false,source_disclosure=false;
    for(const auto& [id,route]:snapshot.routes) {
        if(route.element_id==data_table_row_id("ax/lines",1)+"/cell/2") {
            line_cell=true; assert(snapshot.tree.find(id)->value=="0x1000");
        }
        if(route.element_id==tree_table_toggle_id("ax/sources",1)) {
            source_disclosure=true; assert(snapshot.tree.find(id)->role==AccessibilityRole::Button);
        }
    }
    assert(line_cell && source_disclosure);
}
void real_application_menu_routes_existing_dock_commands_and_focus() {
    auto state=WorkbenchState::create(materials(),"menu");
    View<Workbench> view{Workbench(state)};
    view.bind_keys(key_bindings());
    Scene scene; draw(view,scene);
    assert(state->dock()->close_panel("properties"));
    view.update([](Workbench&,Context<Workbench>& cx) { cx.notify(); });
    draw(view,scene);
    assert(view.focus("menu/lines"));
    assert(view.dispatch(KeyEvent{Key::space,true,static_cast<std::uint8_t>(Modifier::alt)}).handled);
    draw(view,scene);
    assert(state->menus()->open_menu()==1);
    assert(view.tree()->focused_id()=="menu/menus/menu/1/item/0");
    assert(view.dispatch(KeyEvent{Key::down,true}).handled);
    draw(view,scene);
    assert(view.dispatch(KeyEvent{Key::down,true}).handled);
    draw(view,scene);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    draw(view,scene);
    assert(!state->menus()->open_menu() && state->dock()->panel("properties")->open);
    assert(view.tree()->focused_id()==dock_panel_tab_id("menu/dock",*state->dock(),"properties"));
    assert(view.dispatch_action(Action::of(MenuBarOpen{2,{}})).handled);
    draw(view,scene);
    assert(view.dispatch(KeyEvent{Key::tab,true}).handled);
    draw(view,scene);
    assert(!state->menus()->open_menu() && view.tree()->focused_id()=="menu/lines");
}
void command_palette_executes_the_same_application_actions_and_accessibility() {
    auto state=WorkbenchState::create(materials(),"commands");
    View<Workbench> view{Workbench(state)};
    view.bind_keys(key_bindings());
    Scene scene; draw(view,scene);
    assert(state->dock()->close_panel("properties"));
    view.update([](Workbench&,Context<Workbench>& cx) { cx.notify(); });
    draw(view,scene);
    assert(view.focus("commands/lines"));
    assert(view.dispatch(KeyEvent{Key::space,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    draw(view,scene);
    assert(state->palette().is_open() && view.tree()->focused_id()=="commands/palette/query");
    assert(view.dispatch(TextEvent{"properties"}).handled);
    draw(view,scene);
    assert(state->palette().state()->size()==1);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    draw(view,scene);
    assert(!state->palette().is_open() && state->dock()->panel("properties")->open);
    assert(view.tree()->focused_id()==dock_panel_tab_id("commands/dock",*state->dock(),"properties"));
    assert(view.dispatch_action(Action::of(gpui_material_view::ToggleCommands{})).handled);
    draw(view,scene);
    assert(view.dispatch(TextEvent{"loaded source"}).handled);
    draw(view,scene);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    draw(view,scene);
    assert(state->palette().is_open() && !state->palette().state()->error().empty());
    assert(!state->notifications()->empty() && !state->dock()->panel("source")->open);
    assert(view.dispatch(KeyEvent{Key::escape,true}).handled);
    draw(view,scene);
    assert(!state->palette().is_open());
    assert(view.dispatch_action(Action::of(gpui_material_view::ToggleCommands{})).handled);
    draw(view,scene);
    assert(view.dispatch(TextEvent{"properties"}).handled);
    draw(view,scene);
    Element root;
    view.update([&](Workbench& model,Context<Workbench>& cx) { root=model.render(cx); });
    ElementTree tree(root); tree.arrange({0,0,1280,850});
    auto snapshot=build_element_accessibility(root,tree,view.model().accessibility(100));
    std::uint64_t command{};
    const auto row=state->palette().row_id("commands/palette","view.properties");
    for(const auto& [id,route]:snapshot.routes) if(route.element_id==row) command=id;
    assert(command && snapshot.tree.find(command)->label=="Show properties");
    const auto result=dispatch_element_accessibility_action(tree,snapshot,AccessibilityActivate{command},
        [&](std::string_view name,const AccessibilityAction& action) { return view.model().accessibility_action(name,action); });
    assert(std::holds_alternative<std::monostate>(result) && !state->palette().is_open());
}
void source_find_uses_loaded_read_only_text_real_keys_focus_and_ax() {
    auto state=WorkbenchState::create(materials(),"find-app");
    const std::string source="alpha first\nalpha second\nomega alpha\n";
    std::string error;
    assert(state->provide_source("src/alpha.cpp",source,error));
    View<Workbench> view{Workbench(state)};
    view.bind_keys(key_bindings());
    Scene scene; draw(view,scene);
    assert(view.focus("find-app/lines"));
    assert(view.dispatch(KeyEvent{Key::f,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    draw(view,scene);
    assert(state->dock()->active_panel()=="source" && state->source_find()->is_open());
    assert(view.tree()->focused_id()==state->find_query_id());
    assert(view.dispatch(KeyEvent{Key::a,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    PlatformEventAdapter adapter(NativeKeySet::win32);
    WindowEvent native_query{WindowEventKind::text};
    native_query.text="alpha"; native_query.text_cursor=5; native_query.ime_committed=true;
    const auto query_input=adapter.translate(native_query);
    assert(query_input && view.dispatch(*query_input).handled);
    draw(view,scene);
    assert(state->source_find()->matches().size()==3 && state->preview()->selection().begin==12);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    draw(view,scene);
    assert(state->preview()->selection().begin==31 && view.tree()->focused_id()==state->find_query_id());
    assert(view.dispatch(KeyEvent{Key::enter,true,static_cast<std::uint8_t>(Modifier::shift)}).handled);
    draw(view,scene);
    assert(state->preview()->selection().begin==12);
    assert(view.dispatch(KeyEvent{Key::escape,true}).handled);
    draw(view,scene);
    assert(!state->source_find()->is_open());
    assert(view.tree()->focused_id()==text_editor_input_id("find-app/preview"));
    assert(state->preview()->read_only() && state->preview()->text()==source);
    assert(view.dispatch_action(Action::of(FindOpen{false})).handled);
    draw(view,scene);
    Element root;
    view.update([&](Workbench& model,Context<Workbench>& cx) { root=model.render(cx); });
    ElementTree tree(root); tree.arrange({0,0,1280,850});
    auto snapshot=build_element_accessibility(root,tree,view.model().accessibility(100));
    std::uint64_t query{},next{};
    for(const auto& [id,route]:snapshot.routes) {
        if(route.element_id==state->find_query_id()) query=id;
        if(route.element_id=="find-app/source-editor/find/next") next=id;
    }
    assert(query && next && snapshot.tree.find(query)->role==AccessibilityRole::TextInput);
    const auto factory=[&](std::string_view name,const AccessibilityAction& request) {
        return view.model().accessibility_action(name,request);
    };
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        tree,snapshot,AccessibilityValueChange{query,"omega"},factory)));
    assert(state->source_find()->matches().size()==1 && state->preview()->selection().begin==25);
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        tree,snapshot,AccessibilityActivate{next},factory)));
    assert(state->preview()->text()==source && state->preview()->read_only());
}
void loaded_source_go_to_line_uses_normal_application_keys_and_reports_errors() {
    auto state=WorkbenchState::create(materials(),"navigate");
    const std::string source="first\nsecond\nthird\nfourth\n";
    std::string error;
    assert(state->provide_source("src/alpha.cpp",source,error));
    View<Workbench> view{Workbench(state)}; view.bind_keys(key_bindings());
    Scene scene; draw(view,scene);
    assert(view.focus("navigate/lines"));
    assert(view.dispatch(KeyEvent{Key::g,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
    draw(view,scene);
    assert(state->dock()->active_panel()=="source" && state->source_navigation()->is_open());
    assert(state->source_navigation()->query()=="2" && view.tree()->focused_id()==state->navigation_query_id());
    assert(view.dispatch(TextEvent{"4:2"}).handled);
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled); draw(view,scene);
    assert(state->preview()->caret()==20 && view.tree()->focused_id()=="navigate/preview/input");
    assert(state->preview()->read_only() && state->preview()->text()==source);
    assert(view.dispatch_action(Action::of(EditorGoToLine{1000})).handled); draw(view,scene);
    assert(state->source_navigation()->is_open() && !state->source_navigation()->error().empty());
    assert(state->preview()->caret()==20 && view.tree()->focused_id()==state->navigation_query_id());
    assert(view.dispatch(KeyEvent{Key::escape,true}).handled); draw(view,scene);
    assert(!state->source_navigation()->is_open() && view.tree()->focused_id()=="navigate/preview/input");
    auto missing=WorkbenchState::create(materials(),"missing");
    assert(!missing->apply_action(Action::of(GoToLineOpen{})));
    assert(!missing->dock()->panel("source")->open && !missing->notifications()->empty());
}
void actual_record_source_and_query_clipboard_routes_remain_explicit() {
    auto state=WorkbenchState::create(materials(),"copy");
    std::string clipboard; unsigned reads=0,writes=0;
    state->set_clipboard({
        [&](std::size_t limit)->std::expected<std::string,std::string> { ++reads; assert(limit==256); return clipboard; },
        [&](std::string_view text)->std::expected<void,std::string> { ++writes; clipboard=text; return {}; }
    });
    assert(reads==0 && writes==0);
    View<Workbench> view{Workbench(state)}; view.bind_keys(key_bindings());
    Scene scene; draw(view,scene);
    assert(view.focus("copy/lines"));
    const auto control=static_cast<std::uint8_t>(Modifier::control);
    assert(view.dispatch(KeyEvent{Key::c,true,control}).handled);
    const auto record=cx::Json::parse(clipboard);
    assert(record["source"]=="src/alpha.cpp" && record["line"]==2 && record["offset"]==0x1000);
    assert(record["column"]==2 && record["addressKind"]=="rva" && writes==1 && !reads);
    assert(view.dispatch(KeyEvent{Key::c,true,Modifier::control|Modifier::shift}).handled);
    assert(clipboard=="src/alpha.cpp:2:2" && writes==2 && !reads);
    std::string error;
    assert(state->provide_source("src/alpha.cpp","first\nsecond\nthird\nfourth\n",error));
    assert(view.dispatch_action(Action::of(ShowSource{})).handled); draw(view,scene);
    assert(view.dispatch(KeyEvent{Key::c,true,control}).handled);
    assert(clipboard=="second" && writes==3 && !reads);
    const auto source=state->preview()->text();
    assert(view.dispatch(KeyEvent{Key::v,true,control}).handled);
    assert(!reads && state->preview()->text()==source && state->preview()->read_only());
    assert(view.dispatch_action(Action::of(FindOpen{false})).handled); draw(view,scene);
    clipboard="second";
    assert(view.dispatch(KeyEvent{Key::v,true,control}).handled); draw(view,scene);
    assert(reads==1 && state->source_find()->query()=="second" && state->source_find()->matches().size()==1);
    state->set_clipboard({{},[](std::string_view)->std::expected<void,std::string> {
        return std::unexpected("Clipboard busy");
    }});
    assert(view.focus("copy/lines"));
    assert(view.dispatch(KeyEvent{Key::c,true,control}).handled); draw(view,scene);
    assert(state->clipboard_error()=="Clipboard busy" && state->status().find("Clipboard busy")!=std::string::npos);
    assert(state->preview()->text()==source && !state->notifications()->empty());
    const auto missing=WorkbenchState::create(materials(),"no-provider");
    assert(!missing->apply_action(Action::of(CopyRecordedLine{})) && !missing->clipboard_error().empty());
    auto malformed=materials(); malformed.lines.front().source=std::string("\xff",1);
    assert(!WorkbenchState::create(malformed,"malformed")->selected_text());
}
void native_host_uses_the_current_drawn_workbench_ax_frame() {
    auto state=WorkbenchState::create(materials(),"native-ax");
    std::string error;
    assert(state->provide_source("src/alpha.cpp","first\nsecond\nthird\nfourth\n",error));
    View<Workbench> view{Workbench(state)}; view.bind_keys(key_bindings());
    Scene scene; draw(view,scene);
    assert(view.dispatch_action(Action::of(FindOpen{false})).handled); draw(view,scene);
    const auto rendered=view.render_count();
    const auto snapshot=view.accessibility_snapshot(view.model().accessibility(100));
    assert(view.render_count()==rendered);
    std::uint64_t query{};
    for(const auto& [id,route]:snapshot.elements().routes)
        if(route.element_id==state->find_query_id()) query=id;
    assert(query && snapshot.tree().find(query)->role==AccessibilityRole::TextInput);
    auto callback=view.accessibility_callback(snapshot,[&](std::string_view name,const AccessibilityAction& action) {
        return view.model().accessibility_action(name,action);
    });
    assert(callback(*snapshot.tree().find(query),AccessibilityValueChange{query,"second"}));
    assert(state->source_find()->query()=="second" && state->source_find()->matches().size()==1);
    assert(!callback(*snapshot.tree().find(query),AccessibilityValueChange{query,"first"}));
    draw(view,scene);
    const auto current=view.accessibility_snapshot(view.model().accessibility(100));
    assert(current.tree().find(query)->value=="second");
}
}
int main() {
    real_materials_are_owned_and_keep_original_row_identity();
    provided_source_uses_real_read_only_editor_and_recorded_line();
    normal_view_source_selection_commands_and_layout_snapshots();
    complete_accessibility_snapshot_composes_actual_child_metadata();
    real_application_menu_routes_existing_dock_commands_and_focus();
    command_palette_executes_the_same_application_actions_and_accessibility();
    source_find_uses_loaded_read_only_text_real_keys_focus_and_ax();
    loaded_source_go_to_line_uses_normal_application_keys_and_reports_errors();
    actual_record_source_and_query_clipboard_routes_remain_explicit();
    native_host_uses_the_current_drawn_workbench_ax_frame();
}
