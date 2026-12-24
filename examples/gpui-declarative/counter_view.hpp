#pragma once
#include "../../support/cx/gpui/view_context.hpp"
#include <string>

namespace gpui_declarative_demo {
using namespace cx::gpui;
struct Increment { static constexpr std::string_view action_name="counter.increment"; int amount{1}; };
struct Reset { static constexpr std::string_view action_name="counter.reset"; };
struct Counter {
    int count{};
    Element render(Context<Counter>& context) {
        return div().id("counter").size_full().flex_col().p(24).gap(16).bg(rgb(0x171717))
            .text_color(rgb(0xffffff)).key_context("Counter")
            .on_action<Increment>(context.listener([](Counter& self,const Increment& value,Context<Counter>& cx) {
                self.count+=value.amount; cx.notify();
            }))
            .on_action<Reset>(context.listener([](Counter& self,const Reset&,Context<Counter>& cx) {
                self.count=0; cx.notify();
            }))
            .child(text("CX declarative GPUI").text_size(24))
            .child(text("Count: "+std::to_string(count)).id("value").text_size(32))
            .child(div().flex_row().gap(12).h(48)
                .child(div().id("increment").w(160).bg(rgb(0xe5e5e5)).text_color(rgb(0x171717))
                    .rounded(6).px(16).py(12).hover(PaintStyle{}.bg(rgb(0xffffff)))
                    .focused_style(PaintStyle{}.bg(rgb(0xaaccff)))
                    .child("Increment")
                    .on_click(context.listener([](Counter& self,const ClickEvent&,Context<Counter>& cx) {
                        ++self.count; cx.notify();
                    })))
                .child(div().id("reset").w(120).bg(rgb(0x333333)).rounded(6).px(16).py(12)
                    .hover(PaintStyle{}.bg(rgb(0x555555))).child("Reset")
                    .on_click(context.listener([](Counter& self,const ClickEvent&,Context<Counter>& cx) {
                        self.count=0; cx.notify();
                    }))))
            .child(text("Tab: focus   Enter/Space: click   Ctrl+Enter: increment   Ctrl+Backspace: reset").text_size(12));
    }
};
}
