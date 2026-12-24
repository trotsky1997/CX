#include "../../support/cx/gpui/radio_group_element.hpp"
#include "../../support/cx/gpui/calendar_element.hpp"

#include <iostream>

int main() {
    using namespace cx::gpui;
    auto mode=std::make_shared<RadioGroupState>(
        std::vector<RadioGroupItem>{{1,"Debug","debug",true},{2,"Release","release",true}},1);
    View<RadioGroupView> modes(RadioGroupView("build-mode","Build configuration",mode));
    View<CalendarView> date(CalendarView("date",CalendarElement({2026,12,22})));
    Scene modes_scene,date_scene; std::string error;
    if(!modes.draw(modes_scene,{0,0,260,120},error) || !modes.focus("build-mode/item/1")) return 1;
    if(!modes.dispatch(KeyEvent{Key::right,true}).handled) return 1;
    modes_scene.clear();
    if(!modes.draw(modes_scene,{0,0,260,120},error)) return 1;
    if(!date.draw(date_scene,{0,0,300,320},error) || !date.focus("date.day.22")) return 1;
    if(!date.dispatch(KeyEvent{Key::down,true}).handled) return 1;
    date_scene.clear();
    if(!date.draw(date_scene,{0,0,300,320},error)) return 1;
    std::cout<<"Configuration: "<<mode->value().value_or("none")
             <<"\nSelected date: "<<calendar_detail::date_text(date.model().calendar().selected())<<'\n';
}
