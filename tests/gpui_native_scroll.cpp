#include "../support/cx/gpui/platform_events.hpp"
#include "../support/cx/gpui/text_editor_element.hpp"
#include "../support/cx/gpui/data_table_element.hpp"

#include <cassert>
#include <limits>

using namespace cx::gpui;
namespace {
template<class Model> void draw(View<Model>& view,Scene& scene,Rect bounds) {
    for(unsigned frame=0;frame<10;++frame) {
        scene.clear(); std::string error;
        assert(view.draw(scene,bounds,error) && error.empty() && scene.complete());
        if(!view.needs_frame()) return;
    }
    assert(false && "scroll view layout did not settle");
}
void physical_directions_fractional_steps_and_logical_scale() {
    PlatformEventAdapter win(NativeKeySet::win32);
    const auto up=win32_wheel_event(60,{10,20});
    assert(up.delta==-0.5F && up.wheel_axis==WindowWheelAxis::vertical);
    auto translated=win.translate(up);
    assert(translated && std::get<PointerEvent>(*translated).wheel_y==-24);
    assert(std::get<PointerEvent>(*translated).wheel_x==0);
    translated=win.translate(win32_wheel_event(-240,{10,20}));
    assert(translated && std::get<PointerEvent>(*translated).wheel_y==96);
    translated=win.translate(win32_wheel_event(120,{10,20},true));
    assert(translated && std::get<PointerEvent>(*translated).wheel_x==48);
    assert(std::get<PointerEvent>(*translated).wheel_y==0);
    PlatformEventAdapter compact(NativeKeySet::win32,20);
    translated=compact.translate(win32_wheel_event(-60,{10,20}));
    assert(translated && std::get<PointerEvent>(*translated).wheel_y==10);
    auto invalid=up; invalid.delta=std::numeric_limits<float>::quiet_NaN();
    assert(!win.translate(invalid));
    invalid=up; invalid.x=std::numeric_limits<float>::infinity();
    assert(!win.translate(invalid));
    invalid=up; invalid.delta=0;
    assert(!win.translate(invalid));
}
void x11_button_pairs_only_emit_one_wheel_with_correct_axis() {
    PlatformEventAdapter x11(NativeKeySet::x11,32);
    const Point position{8,12};
    for(unsigned button=4;button<=7;++button) {
        const auto pressed=x11_wheel_event(button,true,position);
        assert(pressed && !x11_wheel_event(button,false,position));
        const auto translated=x11.translate(*pressed);
        assert(translated);
        const auto& wheel=std::get<PointerEvent>(*translated);
        assert(wheel.kind==PointerEvent::Kind::wheel && wheel.button==MouseButton::none);
        if(button==4) assert(wheel.wheel_y==-32 && wheel.wheel_x==0);
        if(button==5) assert(wheel.wheel_y==32 && wheel.wheel_x==0);
        if(button==6) assert(wheel.wheel_x==-32 && wheel.wheel_y==0);
        if(button==7) assert(wheel.wheel_x==32 && wheel.wheel_y==0);
    }
    assert(!x11_wheel_event(1,true,position) && !x11_wheel_event(8,true,position));
}
void normal_editor_consumes_both_native_axes_without_changing_selection() {
    TextEditorStyle style; style.cell_width=8; style.padding=0; style.line_height=20;
    auto state=std::make_shared<TextEditorState>(801,style);
    std::string source;
    for(unsigned line=0;line<40;++line) source+=std::string(80,'a')+"\n";
    (void)state->set_text(source); (void)state->set_selection(0,0);
    View<TextEditorView> view(TextEditorView("document",state));
    Scene scene; draw(view,scene,{0,0,160,80});
    assert(view.focus("document/input"));
    PlatformEventAdapter win(NativeKeySet::win32);
    auto event=win.translate(win32_wheel_event(-120,{20,20}));
    assert(event && view.dispatch(*event).handled);
    draw(view,scene,{0,0,160,80});
    assert(state->scroll_offset().y==48 && state->scroll_offset().x==0);
    event=win.translate(win32_wheel_event(120,{20,20},true));
    assert(event && view.dispatch(*event).handled);
    draw(view,scene,{0,0,160,80});
    assert(state->scroll_offset().x==48 && state->scroll_offset().y==48);
    event=win.translate(win32_wheel_event(240,{20,20}));
    assert(event && view.dispatch(*event).handled);
    draw(view,scene,{0,0,160,80});
    assert(state->scroll_offset().y==0 && state->scroll_offset().x==48);
    assert(state->selection().empty() && state->caret()==0 && state->text()==source);
    assert(view.tree()->focused_id()=="document/input");
}
void normal_virtual_table_receives_x11_vertical_wheel_and_keeps_focus() {
    std::vector<DataTableRow> rows;
    for(unsigned row=1;row<=60;++row) rows.push_back({row,{"Row "+std::to_string(row)}});
    auto state=std::make_shared<DataTableState>(
        std::vector<DataTableColumn>{{"Name",140,60,180}},std::move(rows),20,80,0);
    View<DataTableView> view(DataTableView("table",state));
    Scene scene; draw(view,scene,{0,0,240,112});
    assert(view.focus("table"));
    const auto body=view.tree()->bounds("table/viewport");
    assert(body);
    const Point pointer{body->x+10,body->y+10};
    PlatformEventAdapter x11(NativeKeySet::x11);
    const auto wheel=x11_wheel_event(5,true,pointer);
    const auto event=x11.translate(*wheel);
    assert(event && view.dispatch(*event).handled);
    draw(view,scene,{0,0,240,112});
    assert(state->model().scroll_offset()==48 && state->model().visible_range().first==2);
    assert(view.tree()->focused_id()=="table" && !state->model().selected_id());
    const auto horizontal=x11.translate(*x11_wheel_event(7,true,pointer));
    (void)view.dispatch(*horizontal);
    assert(state->model().scroll_offset()==48);
}
}
int main() {
    physical_directions_fractional_steps_and_logical_scale();
    x11_button_pairs_only_emit_one_wheel_with_correct_axis();
    normal_editor_consumes_both_native_axes_without_changing_selection();
    normal_virtual_table_receives_x11_vertical_wheel_and_keeps_focus();
}
