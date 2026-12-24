#include "cx/gpui/calendar_element.hpp"

#include <cassert>
#include <limits>

using namespace cx::gpui;

int main() {
    assert(calendar_is_leap_year(2000));
    assert(!calendar_is_leap_year(1900));
    assert(calendar_days_in_month(2024, 2) == 29);
    assert(calendar_days_in_month(2023, 2) == 28);

    CalendarElementState calendar({2024, 2, 29});
    assert((calendar.visible_month() == CalendarDate{2024, 2, 1}));
    assert(calendar.move_month(1));
    assert((calendar.visible_month() == CalendarDate{2024, 3, 1}));
    assert(calendar.move_month(-1));
    assert((calendar.visible_month() == CalendarDate{2024, 2, 1}));
    assert(calendar.move_days(1));
    assert((calendar.selected() == CalendarDate{2024, 3, 1}));

    CalendarElementState bounded({2024, 2, 28}, CalendarDate{2024, 2, 1}, CalendarDate{2024, 2, 29});
    assert(bounded.enabled({2024, 2, 29}));
    assert(!bounded.enabled({2024, 3, 1}));
    assert(bounded.move_days(1));
    assert(!bounded.move_days(1));
    assert(!bounded.enabled({2024,2,30}));
    assert(calendar_detail::weekday_monday_zero({1,1,1})==0);
    assert(calendar_detail::weekday_monday_zero({2024,2,1})==3);
    CalendarElementState earliest({1,1,1});
    assert(!earliest.move_days(-1) && !earliest.move_month(std::numeric_limits<int>::min()));
    CalendarElementState latest({9999,12,31});
    assert(!latest.move_days(1) && !latest.move_month(std::numeric_limits<int>::max()));

    unsigned changes{};
    View<CalendarView> view(CalendarView("date",
        CalendarElement({2024,1,31},CalendarDate{2024,1,1},CalendarDate{2024,3,31}),
        [&](CalendarDate) { ++changes; }));
    Scene scene; std::string error;
    const auto draw=[&] {
        scene.clear(); assert(view.draw(scene,{0,0,300,320},error) && error.empty() && scene.complete());
    };
    draw();
    assert(view.focus("date.day.31"));
    assert(view.dispatch(KeyEvent{Key::right,true}).handled);
    draw();
    assert((view.model().calendar().selected()==CalendarDate{2024,2,1}) && changes==1);
    assert(view.tree()->focused_id()=="date.day.1");
    assert(view.dispatch_action(Action::of(CalendarPreviousMonth{})).handled);
    draw();
    assert((view.model().calendar().state()->visible_month()==CalendarDate{2024,1,1}));
    assert((view.model().calendar().selected()==CalendarDate{2024,2,1}) && changes==1);
    assert(view.dispatch(KeyEvent{Key::right,true}).handled);
    draw();
    assert((view.model().calendar().selected()==CalendarDate{2024,1,2}) && changes==2);
    assert(view.dispatch_action(Action::of(CalendarChoose{{2024,2,29}})).handled);
    draw();
    assert((view.model().calendar().selected()==CalendarDate{2024,2,29}));
    assert(!view.dispatch_action(Action::of(CalendarChoose{{2024,2,30}})).handled);
    Element root;
    view.update([&](CalendarView& model,Context<CalendarView>& cx) { root=model.render(cx); });
    ElementTree tree(root); tree.arrange({0,0,300,320});
    auto snapshot=build_element_accessibility(root,tree,view.model().accessibility(1000));
    const auto* day=snapshot.tree.find(1000+128+29);
    assert(day && day->role==AccessibilityRole::Button && day->value=="2024-02-29" && day->selected);
    assert(std::holds_alternative<std::monostate>(dispatch_element_accessibility_action(
        tree,snapshot,AccessibilityActivate{1000+128+14})));
    assert((view.model().calendar().selected()==CalendarDate{2024,2,14}));
}
