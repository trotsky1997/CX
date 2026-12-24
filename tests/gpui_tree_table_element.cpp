#include "../support/cx/gpui/tree_table_element.hpp"

#include <cassert>
#include <memory>
#include <string>

using namespace cx::gpui;
namespace {
std::shared_ptr<TreeTableState> variables() {
    return std::make_shared<TreeTableState>(
        std::vector<DataTableColumn>{{"Name",220,120,300},{"Value",120,60,200},{"Type",140,80,200}},
        std::vector<TreeTableRow>{
            {3,2,{"x","12","int"},true}, // Parents need not precede children.
            {1,0,{"Locals","","scope"},true},
            {2,1,{"point","{12, 34}","Point"},true},
            {4,2,{"y","34","int"},true},
            {5,1,{"message","ready","string"},true}});
}
void draw(View<TreeTableView>& view,Scene& scene,Rect viewport={0,0,500,220}) {
    for(unsigned frame=0;frame<8;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,viewport,error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "tree table viewport feedback did not settle");
}
void click(View<TreeTableView>& view,std::string_view id) {
    const auto bounds=view.tree()->clipped_bounds(id);
    assert(bounds && bounds->width>0 && bounds->height>0);
    const Point point{bounds->x+bounds->width/2,bounds->y+bounds->height/2};
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,point,MouseButton::left});
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::up,point,MouseButton::left});
}
void owning_hierarchy_cells_and_normal_view_disclosure() {
    auto state=variables();
    assert(state->tree().size()==5 && state->visible_rows().size()==5);
    assert(state->visible_rows()[2].id==3 && state->visible_rows()[3].id==4);
    assert(state->table().model().rows()[2].cells[1]=="12");
    View<TreeTableView> view(TreeTableView("variables",state));
    Scene scene; draw(view,scene);
    assert(view.tree()->bounds(tree_table_row_id("variables",3)));
    click(view,tree_table_toggle_id("variables",2));
    draw(view,scene);
    assert(state->visible_rows().size()==3 && state->tree().selection()==2);
    assert(!view.tree()->bounds(tree_table_row_id("variables",3)));
    assert(view.tree()->focused_id()==tree_table_row_id("variables",2));
    assert(view.dispatch(KeyEvent{Key::right,true}).handled);
    draw(view,scene);
    assert(state->visible_rows().size()==5);
    assert(view.dispatch(KeyEvent{Key::right,true}).handled);
    draw(view,scene);
    assert(state->tree().selection()==3);
    assert(view.dispatch(KeyEvent{Key::down,true}).handled);
    draw(view,scene);
    assert(state->tree().selection()==4 && state->table().model().selected_id()==4);
    assert(view.dispatch(KeyEvent{Key::left,true}).handled);
    draw(view,scene);
    assert(state->tree().selection()==2);
    assert(view.dispatch(KeyEvent{Key::left,true}).handled);
    draw(view,scene);
    assert(state->visible_rows().size()==3);
    assert(!view.dispatch_action(Action::of(TreeTableSelect{3})).handled);
    assert(view.dispatch_action(Action::of(TreeTableSetExpanded{2,true})).handled);
    draw(view,scene);
    assert(view.dispatch_action(Action::of(TreeTableSelect{4})).handled);
    draw(view,scene);
    assert(state->tree().selection()==4);
    const auto before=state->table().model().rows();
    click(view,data_table_header_id("variables/grid",1));
    assert(state->table().model().rows()[1].id==before[1].id);
    assert(!view.dispatch_action(Action::of(DataTableSort{1,false})).handled);
}

void invalid_parent_graph_preserves_existing_owned_rows_and_selection() {
    auto state=variables();
    assert(state->select(3));
    std::string error;
    const auto original=state->rows();
    assert(!state->set_rows({{1,0,{"Root"},true},{1,0,{"Duplicate"},true}},error));
    assert(!error.empty() && state->tree().size()==5 && state->tree().selection()==3);
    assert(!state->set_rows({{1,0,{"One"},true},{2,0,{"Two"},true}},error));
    assert(!state->set_rows({{1,2,{"Cycle"},true},{2,1,{"Cycle"},true}},error));
    assert(!state->set_rows({{1,0,{"Root"},true},{2,99,{"Orphan"},true}},error));
    assert(state->rows()[0].cells==original[0].cells);
    auto replacement=original;
    replacement[0].cells={"x","99"}; // Missing cells are owned empty strings.
    assert(state->set_rows(std::move(replacement),error));
    assert(error.empty() && state->tree().selection()==3);
    assert(state->table().model().rows()[2].cells[1]=="99");
    assert(state->table().model().rows()[2].cells[2].empty());
    assert(state->set_expanded(2,false));
    assert(state->tree().selection()==2 && state->table().model().selected_id()==2);
    assert(!state->select(3));
    assert(state->select({}) && !state->tree().selection());
}

void existing_virtual_rows_scroll_and_home_end_are_consumed() {
    std::vector<TreeTableRow> rows{{1,0,{"Locals",""},true}};
    for(TreeNodeId id=2;id<202;++id) rows.push_back({id,1,{"value"+std::to_string(id),std::to_string(id)},true});
    auto state=std::make_shared<TreeTableState>(
        std::vector<DataTableColumn>{{"Name",240,100,300},{"Value",140,60,200}},std::move(rows),24,96,1);
    View<TreeTableView> view(TreeTableView("many",state));
    Scene scene; draw(view,scene,{0,0,420,128});
    assert(state->table().model().visible_range().last<10);
    assert(!view.tree()->bounds(tree_table_row_id("many",201)));
    assert(view.focus("many/grid"));
    assert(view.dispatch(KeyEvent{Key::end,true}).handled);
    draw(view,scene,{0,0,420,128});
    assert(state->tree().selection()==201 && state->table().model().scroll_offset()>0);
    assert(view.tree()->bounds(tree_table_row_id("many",201)));
    assert(view.dispatch_action(Action::of(TreeTableSetExpanded{1,false})).handled);
    draw(view,scene,{0,0,420,128});
    assert(state->tree().selection()==1 && state->visible_rows().size()==1);
    assert(state->table().model().scroll_offset()==0);
    assert(view.dispatch(KeyEvent{Key::right,true}).handled);
    draw(view,scene,{0,0,420,128});
    assert(state->visible_rows().size()==201);
    assert(view.dispatch(KeyEvent{Key::home,true}).handled);
    assert(state->tree().selection()==1);
}

void accessibility_exposes_cells_hierarchy_and_real_expand_control() {
    auto state=variables();
    TreeTableElement component("ax",state);
    const auto root=component.render();
    ElementTree tree(root); tree.arrange({0,0,500,220});
    Scene scene; std::string error; assert(tree.paint(scene,error));
    auto snapshot=build_element_accessibility(root,tree,component.accessibility(100));
    std::uint64_t toggle{},cell{},row{};
    for(const auto& [id,route]:snapshot.routes) {
        if(route.element_id==tree_table_toggle_id("ax",2)) toggle=id;
        if(route.element_id==tree_table_row_id("ax",3)+"/cell/1") cell=id;
        if(route.element_id==tree_table_row_id("ax",2)) row=id;
    }
    assert(toggle && cell && row);
    assert(snapshot.tree.find(toggle)->role==AccessibilityRole::Button);
    assert(snapshot.tree.find(cell)->value=="12");
    assert(snapshot.tree.find(row)->expanded && snapshot.tree.find(row)->label.find("level 2")!=std::string::npos);
    assert(std::holds_alternative<std::monostate>(
        dispatch_element_accessibility_action(tree,snapshot,AccessibilityActivate{toggle})));
    assert(state->visible_rows().size()==3 && state->tree().selection()==2);
}
}

int main() {
    owning_hierarchy_cells_and_normal_view_disclosure();
    invalid_parent_graph_preserves_existing_owned_rows_and_selection();
    existing_virtual_rows_scroll_and_home_end_are_consumed();
    accessibility_exposes_cells_hierarchy_and_real_expand_control();
}
