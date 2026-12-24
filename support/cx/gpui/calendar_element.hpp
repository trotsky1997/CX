#pragma once

#include "element.hpp"
#include "element_accessibility.hpp"
#include "view_context.hpp"

#include <array>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <unordered_map>
#include <type_traits>

namespace cx::gpui {

// Proleptic Gregorian civil date. Years are restricted to [1, 9999].
struct CalendarDate {
    int year{1970};
    unsigned month{1};
    unsigned day{1};

    friend constexpr bool operator==(const CalendarDate&, const CalendarDate&) = default;
};

[[nodiscard]] constexpr bool calendar_is_leap_year(int year) noexcept {
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

[[nodiscard]] constexpr unsigned calendar_days_in_month(int year, unsigned month) noexcept {
    constexpr std::array<unsigned, 12> days{31,28,31,30,31,30,31,31,30,31,30,31};
    if (month < 1 || month > 12) return 0;
    return month == 2 && calendar_is_leap_year(year) ? 29 : days[month - 1];
}

[[nodiscard]] constexpr bool calendar_valid_date(CalendarDate date) noexcept {
    return date.year >= 1 && date.year <= 9999 && date.month >= 1 && date.month <= 12 &&
           date.day >= 1 && date.day <= calendar_days_in_month(date.year, date.month);
}

namespace calendar_detail {
[[nodiscard]] constexpr std::int64_t days_from_civil(CalendarDate date) noexcept {
    int year = date.year;
    year -= date.month <= 2;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(year - era * 400);
    const unsigned doy = (153 * (date.month + (date.month > 2 ? -3 : 9)) + 2) / 5 + date.day - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return static_cast<std::int64_t>(era) * 146097 + doe;
}
[[nodiscard]] constexpr CalendarDate civil_from_days(std::int64_t z) noexcept {
    const auto era = (z >= 0 ? z : z - 146096) / 146097;
    const auto doe = static_cast<unsigned>(z - era * 146097);
    const auto yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int year = static_cast<int>(yoe) + static_cast<int>(era) * 400;
    const auto doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const auto mp = (5 * doy + 2) / 153;
    const auto day = doy - (153 * mp + 2) / 5 + 1;
    const auto month = mp + (mp < 10 ? 3 : static_cast<unsigned>(-9));
    year += month <= 2;
    return {year, month, day};
}
[[nodiscard]] constexpr int weekday_monday_zero(CalendarDate date) noexcept {
    // 0001-01-01 is Monday.
    auto value = (days_from_civil(date)-days_from_civil({1,1,1})) % 7;
    if (value < 0) value += 7;
    return static_cast<int>(value);
}
[[nodiscard]] constexpr CalendarDate add_days(CalendarDate date, int delta) noexcept {
    return civil_from_days(days_from_civil(date) + delta);
}
[[nodiscard]] inline std::string two(unsigned value) {
    std::string out;
    out.push_back(static_cast<char>('0' + value / 10));
    out.push_back(static_cast<char>('0' + value % 10));
    return out;
}
[[nodiscard]] inline std::string date_text(CalendarDate date) {
    const auto year=std::to_string(date.year);
    return std::string(4-year.size(),'0')+year+"-"+two(date.month)+"-"+two(date.day);
}
[[nodiscard]] inline std::string month_text(CalendarDate date) {
    constexpr std::array<std::string_view, 12> names{"January","February","March","April","May","June","July","August","September","October","November","December"};
    return std::string(names[date.month - 1]) + " " + std::to_string(date.year);
}
[[nodiscard]] inline std::string day_label(CalendarDate date) {
    constexpr std::array<std::string_view, 12> names{"January","February","March","April","May","June","July","August","September","October","November","December"};
    return std::string(names[date.month - 1]) + " " + std::to_string(date.day) + ", " + std::to_string(date.year);
}
}

struct CalendarPreviousMonth {
    static constexpr std::string_view action_name = "gpui.calendar.previous-month";
};
struct CalendarNextMonth {
    static constexpr std::string_view action_name = "gpui.calendar.next-month";
};
struct CalendarChoose {
    static constexpr std::string_view action_name="gpui.calendar.choose";
    CalendarDate date;
};

class CalendarElementState : public std::enable_shared_from_this<CalendarElementState> {
public:
    using Change = std::function<void(CalendarDate)>;
    enum class Result { ignored, handled, changed };

    explicit CalendarElementState(CalendarDate selected,
                                  std::optional<CalendarDate> minimum = {},
                                  std::optional<CalendarDate> maximum = {})
        : selected_(selected), focused_(selected), visible_{selected.year, selected.month, 1}, minimum_(minimum), maximum_(maximum) {
        validate(selected_);
        if (minimum_) validate(*minimum_);
        if (maximum_) validate(*maximum_);
        if (minimum_ && maximum_ && compare(*minimum_, *maximum_) > 0)
            throw std::invalid_argument("calendar minimum must not exceed maximum");
        if (!in_bounds(selected_)) throw std::invalid_argument("calendar selected date is outside bounds");
    }

    [[nodiscard]] CalendarDate selected() const noexcept { return selected_; }
    [[nodiscard]] CalendarDate visible_month() const noexcept { return visible_; }
    [[nodiscard]] CalendarDate focused_date() const noexcept { return focused_; }
    [[nodiscard]] const std::optional<CalendarDate>& minimum() const noexcept { return minimum_; }
    [[nodiscard]] const std::optional<CalendarDate>& maximum() const noexcept { return maximum_; }
    [[nodiscard]] bool enabled(CalendarDate date) const noexcept { return calendar_valid_date(date) && in_bounds(date); }

    bool select(CalendarDate date) {
        validate(date);
        if (!in_bounds(date)) return false;
        const bool changed=date!=selected_ || visible_.year!=date.year || visible_.month!=date.month || focused_!=date;
        selected_ = date;
        focused_=date;
        visible_ = {date.year, date.month, 1};
        return changed;
    }

    [[nodiscard]] bool can_move_month(int amount) const noexcept {
        if (amount == 0) return false;
        const std::int64_t current = (visible_.year - 1) * 12 + static_cast<int>(visible_.month) - 1;
        const auto next = current + amount;
        if (next < 0 || next >= 9999 * 12) return false;
        CalendarDate candidate{static_cast<int>(next / 12 + 1), static_cast<unsigned>(next % 12 + 1), 1};
        if (minimum_ && compare(candidate, {minimum_->year, minimum_->month, 1}) < 0) return false;
        if (maximum_ && compare(candidate, {maximum_->year, maximum_->month, 1}) > 0) return false;
        if (candidate == visible_) return false;
        return true;
    }
    bool move_month(int amount) noexcept {
        if(!can_move_month(amount)) return false;
        const auto next=static_cast<std::int64_t>(visible_.year-1)*12+visible_.month-1+amount;
        visible_={static_cast<int>(next/12+1),static_cast<unsigned>(next%12+1),1};
        focused_={visible_.year,visible_.month,
                  std::min(focused_.day,calendar_days_in_month(visible_.year,visible_.month))};
        if(minimum_ && compare(focused_,*minimum_)<0) focused_=*minimum_;
        if(maximum_ && compare(focused_,*maximum_)>0) focused_=*maximum_;
        return true;
    }

    bool move_days(int amount) {
        const auto candidate = calendar_detail::add_days(focused_, amount);
        if (!calendar_valid_date(candidate) || !in_bounds(candidate) || (candidate == selected_ && candidate==focused_)) return false;
        selected_ = candidate;
        focused_=candidate;
        visible_ = {candidate.year, candidate.month, 1};
        return true;
    }

    template<class Model>
    [[nodiscard]] Element render(Context<Model>& context, std::string id,
        std::type_identity_t<std::function<void(Model&,CalendarDate)>> on_change = {}) {
        auto self = shared_from_this();
        Element root = div();
        root.id(id).key_context("calendar").focusable().w(280).h(300).flex_col()
            .bg(rgb(0x1c2531)).text_color(rgb(0xeaf0f8));
        root.child(text(calendar_detail::month_text(visible_)).id(id + ".heading").h(24).shrink(0));
        auto navigation = div().id(id+".navigation").flex_row().gap(4).h(32).shrink(0);
        auto nav_button = [&context, self, &id](std::string label, int amount, std::string suffix) {
            Element button = text(std::move(label));
            button.id(id + suffix).focusable().tab_stop().w(36).h(28).enabled(self->can_move_month(amount));
            button.on_click(context.listener([self, amount,id](Model&, const ClickEvent& click, Context<Model>& ctx) {
                if(click.button!=MouseButton::left) return;
                if (self->move_month(amount)) {
                    ctx.request_focus(id+".day."+std::to_string(self->focused_.day)); ctx.notify();
                }
            }));
            return button;
        };
        navigation.child(nav_button("\u25c0", -1, ".previous"));
        navigation.child(nav_button("\u25b6", 1, ".next"));
        root.child(std::move(navigation));
        constexpr std::array<std::string_view, 7> weekdays{"Mon","Tue","Wed","Thu","Fri","Sat","Sun"};
        auto grid = div().id(id+".grid").flex_col().h(216).shrink(0);
        auto header = div().id(id+".weekdays").flex_row().h(24).shrink(0);
        for (std::size_t weekday=0;weekday<weekdays.size();++weekday)
            header.child(text(std::string(weekdays[weekday])).id(id+".weekday."+std::to_string(weekday)).w(36).h(24).shrink(0));
        grid.child(std::move(header));
        const CalendarDate first{visible_.year, visible_.month, 1};
        const int offset = calendar_detail::weekday_monday_zero(first);
        const unsigned count = calendar_days_in_month(visible_.year, visible_.month);
        for (int row = 0; row < 6; ++row) {
            auto line = div().id(id+".week."+std::to_string(row)).flex_row().h(32).shrink(0);
            for (int column = 0; column < 7; ++column) {
                const int number = row * 7 + column - offset + 1;
                if (number < 1 || number > static_cast<int>(count)) {
                    line.child(text("").id(id+".blank."+std::to_string(row*7+column)).w(36).h(32).shrink(0));
                    continue;
                }
                const CalendarDate date{visible_.year, visible_.month, static_cast<unsigned>(number)};
                const bool allowed = in_bounds(date);
                Element cell = text((date == selected_ ? "[" : "") + std::to_string(number) + (date == selected_ ? "]" : ""));
                cell.id(id + ".day." + std::to_string(number)).focusable().enabled(allowed).w(36).h(32).shrink(0)
                    .border(1,Color{0,0,0,0}).focused_style(PaintStyle{}.border_color(rgb(0x8bbcff)));
                cell.on_click(context.listener([self, date, on_change](Model& model, const ClickEvent& click, Context<Model>& ctx) {
                    if(click.button!=MouseButton::left) return;
                    if (self->select(date)) { if (on_change) on_change(model, date); ctx.notify(); }
                }));
                line.child(std::move(cell));
            }
            grid.child(std::move(line));
        }
        root.child(std::move(grid));
        root.capture_input(context.listener([self, on_change,id](Model& model, const InputEvent& event, Context<Model>& ctx) {
            const auto* key = std::get_if<KeyEvent>(&event);
            if (!key || !key->pressed || key->modifiers) return;
            int delta = 0;
            if (key->key == Key::left) delta = -1;
            else if (key->key == Key::right) delta = 1;
            else if (key->key == Key::up) delta = -7;
            else if (key->key == Key::down) delta = 7;
            else return;
            if (self->move_days(delta)) {
                if (on_change) on_change(model, self->selected_);
                ctx.request_focus(id+".day."+std::to_string(self->focused_.day)); ctx.notify();
            }
            ctx.prevent_default(); ctx.stop_propagation();
        }));
        const auto move_month=[self,id](int amount,Context<Model>& ctx) {
            if(self->move_month(amount)) {
                ctx.request_focus(id+".day."+std::to_string(self->focused_.day)); ctx.notify();
            } else ctx.propagate();
        };
        root.template on_action<CalendarPreviousMonth>(context.listener([move_month](Model&, const CalendarPreviousMonth&, Context<Model>& ctx) { move_month(-1,ctx); }));
        root.template on_action<CalendarNextMonth>(context.listener([move_month](Model&, const CalendarNextMonth&, Context<Model>& ctx) { move_month(1,ctx); }));
        root.template on_action<CalendarChoose>(context.listener(
            [self,id,on_change](Model& model,const CalendarChoose& choose,Context<Model>& ctx) {
                if(!self->enabled(choose.date)) { ctx.propagate(); return; }
                const auto previous=self->selected_;
                if(self->select(choose.date)) {
                    if(previous!=self->selected_ && on_change) on_change(model,self->selected_);
                    ctx.request_focus(id+".day."+std::to_string(choose.date.day)); ctx.notify();
                }
            }));
        return root;
    }

private:
    static void validate(CalendarDate date) {
        if (!calendar_valid_date(date)) throw std::invalid_argument("calendar date is invalid");
    }
    static int compare(CalendarDate a, CalendarDate b) noexcept {
        if (a.year != b.year) return a.year < b.year ? -1 : 1;
        if (a.month != b.month) return a.month < b.month ? -1 : 1;
        return a.day == b.day ? 0 : (a.day < b.day ? -1 : 1);
    }
    bool in_bounds(CalendarDate date) const noexcept {
        return (!minimum_ || compare(date, *minimum_) >= 0) && (!maximum_ || compare(date, *maximum_) <= 0);
    }
    CalendarDate selected_;
    CalendarDate focused_;
    CalendarDate visible_;
    std::optional<CalendarDate> minimum_, maximum_;
};

class CalendarElement {
public:
    explicit CalendarElement(CalendarDate selected, std::optional<CalendarDate> minimum = {},
                             std::optional<CalendarDate> maximum = {})
        : state_(std::make_shared<CalendarElementState>(selected, minimum, maximum)) {}
    [[nodiscard]] const std::shared_ptr<CalendarElementState>& state() const noexcept { return state_; }
    [[nodiscard]] CalendarDate selected() const noexcept { return state_->selected(); }
    bool select(CalendarDate date) { return state_->select(date); }

    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::string key, std::uint64_t base,
                                                                    std::string label = "Calendar") const {
        if (!base || base > std::numeric_limits<std::uint64_t>::max()-256)
            throw std::invalid_argument("calendar accessibility IDs require available space");
        std::unordered_map<std::string,ElementAccessibilityMetadata> metadata;
        const auto add=[&](std::string id,std::uint64_t number,AccessibilityRole role,std::string label,
                           bool focusable=false,std::string value={},bool selected=false) {
            ElementAccessibilityMetadata item;
            item.id=number; item.role=role; item.label=std::move(label); item.focusable=focusable;
            item.value=std::move(value); item.selected=selected;
            metadata.emplace(std::move(id),std::move(item));
        };
        add(key,base,AccessibilityRole::Group,label,true);
        add(key+".heading",base+1,AccessibilityRole::Label,calendar_detail::month_text(state_->visible_month()));
        add(key+".navigation",base+2,AccessibilityRole::Group,"Calendar navigation");
        add(key+".previous",base+3,AccessibilityRole::Button,"Previous month",true);
        add(key+".next",base+4,AccessibilityRole::Button,"Next month",true);
        add(key+".grid",base+5,AccessibilityRole::Group,"Days");
        add(key+".weekdays",base+6,AccessibilityRole::Group,"Weekdays");
        constexpr std::array<std::string_view,7> weekdays{"Monday","Tuesday","Wednesday","Thursday","Friday","Saturday","Sunday"};
        for(std::size_t weekday=0;weekday<7;++weekday)
            add(key+".weekday."+std::to_string(weekday),base+8+weekday,AccessibilityRole::Label,std::string(weekdays[weekday]));
        for(unsigned row=0;row<6;++row)
            add(key+".week."+std::to_string(row),base+16+row,AccessibilityRole::Group,"Week "+std::to_string(row+1));
        for(unsigned blank=0;blank<42;++blank)
            add(key+".blank."+std::to_string(blank),base+32+blank,AccessibilityRole::Label,"");
        const auto month=state_->visible_month();
        for(unsigned day=1;day<=calendar_days_in_month(month.year,month.month);++day) {
            const CalendarDate date{month.year,month.month,day};
            add(key+".day."+std::to_string(day),base+128+day,AccessibilityRole::Button,
                calendar_detail::day_label(date),true,calendar_detail::date_text(date),state_->selected()==date);
        }
        return [metadata=std::move(metadata)](const Element& element)->std::optional<ElementAccessibilityMetadata> {
            const auto found=metadata.find(element.id());
            return found==metadata.end()?std::nullopt:std::optional<ElementAccessibilityMetadata>{found->second};
        };
    }

    template<class Model>
    [[nodiscard]] Element render(Context<Model>& context, std::string id,
        std::type_identity_t<std::function<void(Model&, CalendarDate)>> on_change = {}) const {
        return state_->template render<Model>(context, std::move(id), std::move(on_change));
    }
private:
    std::shared_ptr<CalendarElementState> state_;
};

class CalendarView {
public:
    CalendarView(std::string key,CalendarElement calendar,std::function<void(CalendarDate)> changed={})
        :key_(std::move(key)),calendar_(std::move(calendar)),changed_(std::move(changed)) {
        if(key_.empty()) throw std::invalid_argument("calendar view requires a key");
    }
    [[nodiscard]] const CalendarElement& calendar() const noexcept { return calendar_; }
    [[nodiscard]] Element render(Context<CalendarView>& context) {
        return calendar_.render<CalendarView>(context,key_,[](CalendarView& model,CalendarDate date) {
            if(model.changed_) model.changed_(date);
        });
    }
    [[nodiscard]] ElementAccessibilityMetadataLookup accessibility(std::uint64_t base) const {
        return calendar_.accessibility(key_,base);
    }
private:
    std::string key_;
    CalendarElement calendar_;
    std::function<void(CalendarDate)> changed_;
};

} // namespace cx::gpui
