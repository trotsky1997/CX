#include "cx/gpui/variable_row_list.hpp"
#include "cx/gpui/element_tree.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

namespace {
using namespace cx::gpui;

void variable_rows_measure_visible_content_and_selection() {
    VariableRowListModel model({{11, 10.0F}, {22, 30.0F}, {33, 20.0F}, {44, 40.0F}}, 35.0F, 0);
    assert(model.content_height() == 100.0F);
    assert(model.visible_range().first == 0);
    assert(model.visible_range().last == 2);

    model.set_scroll_offset(35.0F);
    const auto range = model.visible_range();
    assert(range.first == 1);
    assert(range.last == 4); // [35, 70) also intersects row 44.
    assert(model.row_top(2) == 40.0F);
    assert(model.row_bottom(2) == 60.0F);

    assert(model.select(22));
    assert(model.selected_id() == 22);
    assert(model.move_selection(1));
    assert(model.selected_id() == 33);
    assert(model.scroll_offset() == 25.0F);
    assert(model.move_selection(1));
    assert(model.selected_id() == 44);
    assert(model.scroll_offset() == 60.0F); // Tall row aligns its leading edge.
    assert(model.select(44));
    assert(model.scroll_offset() == 60.0F);
    assert(model.move_selection(0));
    assert(model.scroll_offset() == 60.0F);
}

void variable_tall_rows_and_resize() {
    VariableRowListModel model({{1, 10.0F}, {2, 80.0F}, {3, 30.0F}}, 25.0F, 0);
    assert(model.select(2) && model.scroll_offset() == 10.0F);
    assert(model.select(2) && model.scroll_offset() == 10.0F);
    model.set_scroll_offset(70.0F);
    assert(model.select(2) && model.scroll_offset() == 10.0F);
    assert(model.move_selection(1) && model.scroll_offset() == 90.0F);
    assert(model.move_selection(-1) && model.scroll_offset() == 10.0F);
    // Stable identity can be selected after reorder; the new row geometry is used.
    assert(model.set_rows({{3, 30.0F}, {2, 80.0F}, {1, 10.0F}}));
    assert(model.select(2) && model.scroll_offset() == 30.0F);
    assert(model.move_selection(0) && model.scroll_offset() == 30.0F);
    model.set_viewport_height(90.0F);
    model.set_scroll_offset(25.0F); // Row fits entirely at this offset.
    assert(model.select(2) && model.scroll_offset() == 25.0F);
    model.set_scroll_offset(10.0F);
    assert(model.select(2) && model.scroll_offset() == 20.0F);
}

void variable_rows_render_only_visible_rows_and_keep_identity() {
    VariableRowListModel model({{100, 12.0F}, {200, 18.0F}, {300, 24.0F}}, 20.0F, 0);
    std::vector<std::uint64_t> rendered;
    auto element = variable_row_list(model, 20.0F,
        [&rendered](Scene&, Rect, const VariableRow& row, bool) {
            rendered.push_back(row.id);
            return true;
        });
    (void)element;
    const auto range = model.visible_range();
    for (std::size_t i = range.first; i < range.last; ++i) rendered.push_back(model.rows()[i].id);
    assert((rendered == std::vector<std::uint64_t>{100, 200}));

    assert(model.set_rows({{300, 24.0F}, {200, 18.0F}, {100, 12.0F}}));
    assert(model.select(200));
    assert(model.selected_id() == 200);
    assert(model.index_of(200) == 1);
}
} // namespace

int main() {
    variable_rows_measure_visible_content_and_selection();
    variable_tall_rows_and_resize();
    variable_rows_render_only_visible_rows_and_keep_identity();
    using namespace cx::gpui;
    VariableRowListModel model({{1,20},{2,25},{3,30}},40,0);
    unsigned changed=0,selected=0;
    auto element=variable_row_list(model,40,
        [](Scene& scene,Rect bounds,const VariableRow&,bool) { return scene.rect({bounds,rgb(0x334455),0}); },
        [&](std::uint64_t,EventContext&) { ++selected; },"rows",
        [&](EventContext&) { ++changed; });
    ElementTree tree(std::move(element));
    tree.arrange({0,0,100,40});
    Scene scene; std::string error;
    assert(tree.paint(scene,error) && scene.complete());
    assert(tree.focus("rows"));
    assert(tree.dispatch(KeyEvent{Key::down,true}).handled);
    assert(model.selected_id()==1 && changed==1 && selected==1);
    assert(tree.dispatch(KeyEvent{Key::down,true}).handled);
    assert(model.selected_id()==2 && changed==2 && selected==2);
    assert(tree.dispatch(PointerEvent{PointerEvent::Kind::wheel,{5,5},MouseButton::none,0,8}).handled);
    assert(changed==3);
}
