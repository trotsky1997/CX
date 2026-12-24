#include "../support/cx/gpui/view_context.hpp"
#include <cstdlib>
#include <optional>
#include <string>
using namespace cx::gpui;
namespace {
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
struct Add { static constexpr std::string_view action_name="counter.add"; int amount{1}; };
struct Counter {
    int value{};
    bool notify_during_render{}, fail_render{}, reverse{};
    Element render(Context<Counter>& context) {
        if (fail_render) throw std::runtime_error("render failed intentionally");
        if (notify_during_render) { notify_during_render=false; context.notify(); }
        Element button=div().id("add").size(100,40).bg(rgb(0x111111)).hover(PaintStyle{}.bg(rgb(0x222222)))
            .child("Count: "+std::to_string(value))
            .on_click(context.listener([](Counter& self,const ClickEvent&,Context<Counter>& cx){++self.value; cx.notify();}));
        Element other=div().id("other").size(100,20).focusable();
        Element root=div().key_context("Counter").on_action<Add>(context.listener([](Counter& self,const Add& add,Context<Counter>& cx){self.value+=add.amount; cx.notify();}));
        if (reverse) root.child(other).child(button); else root.child(button).child(other);
        return root;
    }
};
std::string text_of(const Scene& scene) {
    for (const auto& command : scene.commands()) if (const auto* text=std::get_if<DrawText>(&command)) return text->text;
    return {};
}
void draw(View<Counter>& view,Scene& scene) {
    scene.clear(); std::string error; require(view.draw(scene,{0,0,240,120},error)); require(error.empty() && scene.complete());
}
}
int main() {
    {
        View<Counter> view(Counter{}); Scene scene; int wakes=0;
        view.on_invalidate([&]{++wakes;}); draw(view,scene);
        require(text_of(scene)=="Count: 0" && view.render_count()==1 && !view.needs_frame());
        view.update([](Counter& counter){counter.value=9;});
        require(!view.needs_frame()); draw(view,scene);
        require(text_of(scene)=="Count: 0" && view.render_count()==1); // Explicit notify is required.
        view.context().notify(); require(wakes==1 && view.needs_frame()); draw(view,scene);
        require(text_of(scene)=="Count: 9" && view.render_count()==2 && !view.needs_frame());
        (void)view.dispatch(PointerEvent{PointerEvent::Kind::move,{5,5}});
        require(view.needs_frame()); draw(view,scene); require(view.render_count()==2);
        bool hovered=false;
        for (const auto& command : scene.commands()) if (const auto* rect=std::get_if<DrawRect>(&command)) hovered=hovered || rect->color.r==0x22;
        require(hovered);
    }
    {
        View<Counter> view(Counter{}); Scene scene; draw(view,scene); require(view.focus("add"));
        view.bind_keys({{"ctrl-enter",Action::of(Add{5}),"Counter"}});
        require(view.dispatch(KeyEvent{Key::enter,true,static_cast<std::uint8_t>(Modifier::control)}).handled);
        require(view.model().value==5); draw(view,scene); require(text_of(scene)=="Count: 5");
        (void)view.dispatch(PointerEvent{PointerEvent::Kind::down,{5,5},MouseButton::left});
        view.context().notify(); draw(view,scene); // A keyed press survives a rebuilt tree.
        require(view.dispatch(PointerEvent{PointerEvent::Kind::up,{5,5},MouseButton::left}).handled);
        require(view.model().value==6); draw(view,scene);
        view.update([](Counter& counter,Context<Counter>& cx){counter.reverse=true; cx.notify();}); draw(view,scene);
        require(view.tree()->focused_id()=="add");
        require(view.tree()->bounds("add")->y==20);
    }
    {
        Counter counter; counter.notify_during_render=true; View<Counter> view(std::move(counter)); Scene scene;
        draw(view,scene); require(view.needs_frame());
        draw(view,scene); require(!view.needs_frame() && view.render_count()==2);
        view.context().request_focus("other"); require(view.needs_frame()); draw(view,scene);
        require(view.tree()->focused_id()=="other");
    }
    {
        View<Counter> view(Counter{}); Scene scene; draw(view,scene);
        view.update([](Counter& counter,Context<Counter>& cx){counter.fail_render=true; cx.notify();});
        Scene destination(4); require(destination.rect({{0,0,1,1},rgb(0),0})); std::string error;
        require(!view.draw(destination,{0,0,240,120},error));
        require(error=="render failed intentionally" && destination.commands().size()==1 && view.needs_frame());
        require(view.tree()->bounds("add")); // Previous successful tree remains available.
    }
    {
        ClickListener escaped; std::optional<Context<Counter>> context; int calls=0;
        {
            View<Counter> view(Counter{}); context=view.context();
            escaped=context->listener([&](Counter&,const ClickEvent&,Context<Counter>&){++calls;});
        }
        EventContext route; escaped(ClickEvent{},route); require(calls==0);
        bool expired=false; try { context->notify(); } catch (const std::logic_error&) { expired=true; }
        require(expired);
    }
    {
        View<Counter> view(Counter{}); Dispatcher dispatcher(4); Scene scene; draw(view,scene);
        require(view.context().post(dispatcher,[](Counter& counter,Context<Counter>& cx){counter.value=42; cx.notify();}));
        require(view.model().value==0 && dispatcher.pending()==1);
        require(dispatcher.run_pending(4)==1 && view.model().value==42); draw(view,scene);
        require(text_of(scene)=="Count: 42");
        std::optional<Context<Counter>> escaped_event;
        auto listener=view.context().listener([&](Counter&,const ClickEvent&,Context<Counter>& cx){escaped_event=cx;});
        EventContext route; listener(ClickEvent{},route);
        escaped_event->stop_propagation(); // The borrowed route has expired; no retained raw pointer.
        require(!route.stopped());
    }
}
