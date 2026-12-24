#include "../support/cx/gpui/data_table_element.hpp"
#include "../support/cx/gpui/accessibility_win.hpp"

#include <cassert>
#include <memory>
#include <string>
#include <vector>

using namespace cx::gpui;

namespace {
void draw(View<DataTableView>& view,Scene& scene,Rect viewport={0,0,320,112}) {
    for(unsigned frame=0;frame<3;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,viewport,error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "table viewport must settle after its layout notification");
}
bool scene_text(const Scene& scene,const std::string& value) {
    for(const auto& command:scene.commands())
        if(const auto* text=std::get_if<DrawText>(&command);text && text->text==value) return true;
    return false;
}
void click(View<DataTableView>& view,const std::string& id) {
    const auto bounds=view.tree()->clipped_bounds(id);
    assert(bounds && bounds->width>0 && bounds->height>0);
    const Point point{bounds->x+bounds->width/2,bounds->y+bounds->height/2};
    (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,point,MouseButton::left});
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::up,point,MouseButton::left}).handled);
}
std::vector<DataTableColumn> columns() {
    return {{"Name",100,40,200},{"Group",80,30,140}};
}
std::vector<DataTableRow> rows() {
    return {{30,{"Zed","B"}},{10,{"Ada","A"}},{20,{"Bo","B"}},{40,{"Mia","C"}},
            {50,{"Kai","C"}},{60,{"Uma","B"}},{70,{"Eve","A"}},{80,{"Ivy","A"}}};
}
void owning_cells_layout_selection_and_sort() {
    auto input=rows();
    auto state=std::make_shared<DataTableState>(columns(),input,20,80,1);
    input[0].cells[0]="caller mutation";
    View<DataTableView> view(DataTableView("people",state));
    Scene scene; draw(view,scene);
    assert(scene_text(scene,"Name") && scene_text(scene,"Zed") && !scene_text(scene,"caller mutation"));
    assert(!view.tree()->bounds(data_table_row_id("people",80)));
    const auto name_header=view.tree()->bounds(data_table_header_id("people",0));
    const auto group_header=view.tree()->bounds(data_table_header_id("people",1));
    const auto first_name=view.tree()->bounds(data_table_row_id("people",30)+"/cell/0");
    const auto first_group=view.tree()->bounds(data_table_row_id("people",30)+"/cell/1");
    assert(name_header && group_header && first_name && first_group);
    assert(name_header->x==first_name->x && group_header->x==first_group->x);
    assert(name_header->width==first_name->width && group_header->width==first_group->width);
    assert(first_name->y>=name_header->y+name_header->height);
    click(view,data_table_row_id("people",10));
    draw(view,scene);
    assert(state->model().selected_id()==10 && view.tree()->focused_id()==data_table_row_id("people",10));
    click(view,data_table_header_id("people",0));
    draw(view,scene);
    assert(state->sort_order() && state->sort_order()->ascending);
    assert(state->model().rows().front().id==10 && state->model().selected_id()==10);
    assert(view.tree()->focused_id()==data_table_header_id("people",0));
    click(view,data_table_header_id("people",0));
    draw(view,scene);
    assert(!state->sort_order()->ascending && state->model().rows().front().id==30);
    assert(state->model().selected_id()==10);
    assert(view.dispatch_action(Action::of(DataTableSort{1,true})).handled);
    draw(view,scene);
    assert(state->sort_order()->column==1 && state->model().rows()[0].cells[1]=="A");
    assert(!view.dispatch_action(Action::of(DataTableSort{99,true})).handled);
    const auto before=state->model().columns()[0].width;
    view.update([](DataTableView& self,Context<DataTableView>& cx) {
        assert(self.state()->resize_column(0,180)); cx.notify();
    });
    draw(view,scene);
    assert(state->model().columns()[0].width!=before);
    const auto visible=state->model().visible_range();
    const auto id=state->model().rows()[visible.first].id;
    assert(view.tree()->bounds(data_table_header_id("people",1))->x==
           view.tree()->bounds(data_table_row_id("people",id)+"/cell/1")->x);
}

void keyboard_scroll_and_partial_rows_use_real_nodes() {
    std::vector<DataTableRow> input;
    for(unsigned i=0;i<100;++i) input.push_back({i,{"Row "+std::to_string(i),"Group"}});
    auto state=std::make_shared<DataTableState>(columns(),std::move(input),20,80,0);
    View<DataTableView> view(DataTableView("large",state));
    Scene scene; draw(view,scene);
    assert(view.tree()->size()<100);
    assert(view.focus("large"));
    assert(view.dispatch(KeyEvent{Key::down,true}).handled);
    draw(view,scene);
    assert(state->model().selected_id()==0);
    assert(view.dispatch(KeyEvent{Key::end,true}).handled);
    draw(view,scene);
    assert(state->model().selected_id()==99 && state->model().scroll_offset()==1920);
    assert(view.tree()->bounds(data_table_row_id("large",99)) && !view.tree()->bounds(data_table_row_id("large",0)));
    const auto body=view.tree()->bounds("large/viewport");
    assert(body && body->height==80);
    assert(view.dispatch(PointerEvent{PointerEvent::Kind::wheel,{20,body->y+10},MouseButton::none,0,-25}).handled);
    draw(view,scene);
    assert(state->model().scroll_offset()==1895);
    const auto partial=view.tree()->bounds(data_table_row_id("large",94));
    const auto clipped=view.tree()->clipped_bounds(data_table_row_id("large",94));
    assert(partial && clipped && partial->y==body->y-15 && clipped->y==body->y && clipped->height==5);
    assert(view.tree()->focused_id()=="large");
    click(view,data_table_row_id("large",94));
    draw(view,scene);
    assert(state->model().selected_id()==94 && state->model().scroll_offset()==1880);
    assert(view.dispatch(KeyEvent{Key::home,true}).handled);
    draw(view,scene);
    assert(state->model().selected_id()==0 && state->model().scroll_offset()==0);
    assert(view.dispatch(KeyEvent{Key::escape,true}).handled);
    draw(view,scene);
    assert(!state->model().selected_id() && view.tree()->focused_id()=="large");
    draw(view,scene,{0,0,320,72});
    assert(state->model().viewport_height()==40 && state->model().visible_range().last<=3);
}

void replacement_is_owning_and_retains_only_surviving_ids() {
    auto state=std::make_shared<DataTableState>(columns(),rows(),20,80);
    assert(state->select(10) && state->sort(0));
    const auto first=state->model().rows().front().id;
    assert(!state->set_rows({{9,{"One"}},{9,{"Duplicate"}}}));
    assert(state->model().rows().front().id==first && state->model().selected_id()==10);
    assert(state->set_rows({{10,{"Ada","A"}},{2,{"Aaron"}},{3,{"Zed","B","ignored"}}}));
    assert(state->model().selected_id()==10 && state->model().rows().front().id==2);
    assert(state->model().rows()[0].cells.size()==2 && state->model().rows()[0].cells[1].empty());
    assert(state->set_rows({{2,{"Aaron","A"}}}) && !state->model().selected_id());
    bool duplicate=false;
    try { DataTableState invalid(columns(),{{1,{"One"}},{1,{"Duplicate"}}}); }
    catch(const std::invalid_argument&) { duplicate=true; }
    assert(duplicate);
    View<DataTableView> view(DataTableView("empty",state));
    Scene scene; draw(view,scene);
    Dispatcher dispatcher(4);
    assert(view.context().post(dispatcher,[](DataTableView& self,Context<DataTableView>& cx) {
        assert(self.state()->set_rows({})); cx.notify();
    }));
    assert(dispatcher.run_pending(4)==1);
    draw(view,scene);
    assert(scene_text(scene,"No rows") && view.tree()->bounds("empty/empty"));
    assert(!view.dispatch_action(Action::of(DataTableMoveSelection{1})).handled);
}

void accessibility_sort_selection_and_clipping_follow_the_current_layout() {
    auto state=std::make_shared<DataTableState>(columns(),rows(),20,80,1);
    DataTableElement component("ax",state);
    const DataTableAccessibilityIds ids(100,2);
    auto root=component.render();
    ElementTree tree(root);
    tree.arrange({0,0,320,112});
    Scene scene; std::string error;
    assert(tree.paint(scene,error));
    auto snapshot=build_element_accessibility(root,tree,component.accessibility(100));
    assert(snapshot.tree.find(ids.table())->role==AccessibilityRole::Table);
    assert(snapshot.tree.find(ids.column(0))->role==AccessibilityRole::ColumnHeader);
    assert(snapshot.tree.find(ids.row(30))->role==AccessibilityRole::Row);
    assert(snapshot.tree.find(ids.cell(30,0))->role==AccessibilityRole::Cell);
    assert(snapshot.tree.find(ids.cell(30,0))->value=="Zed");
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        tree,snapshot,AccessibilityActivate{ids.column(0)})));
    assert(state->sort_order() && state->sort_order()->ascending);
    auto sorted_root=component.render();
    ElementTree sorted(sorted_root); sorted.arrange({0,0,320,112});
    auto sorted_ax=build_element_accessibility(sorted_root,sorted,component.accessibility(100));
    assert(sorted_ax.tree.find(ids.column(0))->value=="ascending");
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        sorted,sorted_ax,AccessibilityActivate{ids.row(10)})));
    auto selected_root=component.render();
    ElementTree selected(selected_root); selected.arrange({0,0,320,112});
    auto selected_ax=build_element_accessibility(selected_root,selected,component.accessibility(100));
    assert(selected_ax.tree.find(ids.row(10))->selected);
    assert((msaa_state(*selected_ax.tree.find(ids.row(10)))&0x00000002)!=0);
    static_assert(msaa_role(AccessibilityRole::Table)==0x18);
    static_assert(msaa_role(AccessibilityRole::Row)==0x1c);
    static_assert(msaa_role(AccessibilityRole::ColumnHeader)==0x19);
    static_assert(msaa_role(AccessibilityRole::Cell)==0x1d);
    assert(state->scroll_to(5));
    auto partial_root=component.render();
    ElementTree partial(partial_root); partial.arrange({0,0,320,112});
    auto partial_ax=build_element_accessibility(partial_root,partial,component.accessibility(100));
    const auto row=partial_ax.tree.find(ids.row(state->model().rows().front().id));
    assert(row && row->bounds.y==32 && row->bounds.height==15);
    const auto hit=partial_ax.tree.hit_test(10,10);
    assert(hit && hit->role!=AccessibilityRole::Row && hit->role!=AccessibilityRole::Cell);
}
}

int main() {
    owning_cells_layout_selection_and_sort();
    keyboard_scroll_and_partial_rows_use_real_nodes();
    replacement_is_owning_and_retains_only_surviving_ids();
    accessibility_sort_selection_and_clipping_follow_the_current_layout();
}
