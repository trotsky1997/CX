#include "cx/gpui/toast_element.hpp"

#include <cassert>
#include <chrono>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace cx::gpui;
using namespace std::chrono_literals;

namespace {

void queue_lifecycle() {
    ToastQueue queue(2);
    std::vector<std::pair<ToastId, ToastDismissReason>> events;
    queue.on_dismiss([&](const Toast& toast, ToastDismissReason reason) {
        events.emplace_back(toast.id, reason);
        assert(!queue.find(toast.id));
    });
    const auto first = queue.push("Saved", ToastSeverity::success, 100ms);
    const auto second = queue.push("Connection lost", ToastSeverity::error, std::nullopt, false);
    assert(first && second && *first != *second);
    assert(!queue.push("Full"));
    assert(queue.items().size() == 2);
    assert(!queue.dismiss(*second, ToastDismissReason::action));
    assert(!queue.tick(0ms));
    assert(!queue.tick(40ms));
    assert(queue.find(*first)->remaining == 60ms);
    assert(queue.tick(60ms));
    assert(!queue.find(*first));
    assert(queue.find(*second));
    assert(events.size() == 1 && events[0].first == *first);
    assert(events[0].second == ToastDismissReason::elapsed);
    const auto third = queue.push("Retry", ToastSeverity::warning);
    assert(third && *third > *second);
    assert(queue.dismiss(*third, ToastDismissReason::action));
    assert(!queue.dismiss(*third));
    assert(queue.clear());
    assert(!queue.clear());
    assert(queue.empty());
    assert(events.size() == 3);
    assert(events[1].second == ToastDismissReason::action);
    assert(events[2].second == ToastDismissReason::programmatic);
}

void expiration_and_callbacks() {
    ToastQueue queue(3);
    const auto a = queue.push("A", ToastSeverity::info, 1ms);
    const auto b = queue.push("B", ToastSeverity::warning, 2ms);
    const auto c = queue.push("C", ToastSeverity::success, 10ms);
    assert(a && b && c);
    std::vector<ToastId> expired;
    std::optional<ToastId> inserted;
    queue.on_dismiss([&](const Toast& toast, ToastDismissReason reason) {
        if (reason != ToastDismissReason::elapsed) return;
        assert(!queue.find(*a) && !queue.find(*b));
        assert(toast.remaining == 0ms);
        expired.push_back(toast.id);
        if (!inserted) inserted = queue.push("New", ToastSeverity::info, 1ms);
    });
    assert(queue.tick(2ms));
    assert((expired == std::vector<ToastId>{*a, *b}));
    assert(inserted && queue.find(*inserted)->remaining == 1ms);
    assert(queue.find(*c)->remaining == 8ms);
    assert(queue.tick(1ms));
    assert(!queue.find(*inserted));
    assert(queue.find(*c));
}

void invalid_inputs() {
    bool threw = false;
    try { ToastQueue invalid(0); } catch (const std::invalid_argument&) { threw = true; }
    assert(threw);
    ToastQueue queue;
    threw = false;
    try { (void)queue.push("Invalid", ToastSeverity::info, 0ms); }
    catch (const std::invalid_argument&) { threw = true; }
    assert(threw && queue.empty());
    threw = false;
    try { (void)queue.tick(-1ms); } catch (const std::invalid_argument&) { threw = true; }
    assert(threw);
    ToastStyle style;
    style.height = std::numeric_limits<float>::infinity();
    threw = false;
    try { ToastElement invalid(style); } catch (const std::invalid_argument&) { threw = true; }
    assert(threw);
    threw = false;
    try { ToastView invalid(""); } catch (const std::invalid_argument&) { threw = true; }
    assert(threw);
}

void layout_and_snapshot() {
    ToastStyle style;
    ToastElement element(style);
    const auto size = element.measure({120, 20});
    assert(size.width == 120 && size.height == 20);
    const auto empty = element.measure({-1, std::numeric_limits<float>::quiet_NaN()});
    assert(empty.width == 0 && empty.height == 0);
    ToastQueue queue;
    const auto id = queue.push("Owned message", ToastSeverity::warning);
    assert(id);
    auto snapshot = element.render(*queue.find(*id));
    assert(queue.dismiss(*id));
    ElementTree tree(std::move(snapshot));
    tree.arrange({0, 0, 240, 52});
    Scene scene;
    std::string error;
    assert(tree.paint(scene, error));
}

void view_lifecycle() {
    View<ToastView> view(std::in_place, "status", 2);
    std::optional<ToastId> id;
    view.update([&](ToastView& model, Context<ToastView>& context) {
        id = model.push("Saved", ToastSeverity::success, 100ms, true, context);
    });
    assert(id && view.needs_frame());
    assert(view.model().dismiss_key(*id) == "status/" + std::to_string(*id) + "/dismiss");
    const auto lookup = view.model().accessibility(100);
    auto control = div();
    control.id(view.model().dismiss_key(*id));
    const auto metadata = lookup(control);
    assert(metadata && metadata->id == 103 && metadata->role == AccessibilityRole::Button);
    assert(metadata->label == "Dismiss Success: Saved");
    Scene scene;
    std::string error;
    assert(view.draw(scene, {0, 0, 400, 160}, error));
    assert(!view.needs_frame());
    const auto renders = view.render_count();
    assert(view.focus(view.model().dismiss_key(*id)));
    scene.clear(); assert(view.draw(scene,{0,0,400,160},error));
    view.update([](ToastView& model, Context<ToastView>& context) {
        assert(!model.tick(40ms, context));
    });
    assert(!view.needs_frame());
    view.update([](ToastView& model, Context<ToastView>& context) {
        assert(model.tick(60ms, context));
    });
    assert(view.model().queue().empty());
    assert(view.needs_frame());
    assert(view.draw(scene, {0, 0, 400, 160}, error));
    assert(view.render_count() > renders);
    assert(!view.focus("status/1/dismiss"));
}

void dismiss_and_identity() {
    View<ToastView> view(std::in_place, "notifications", 2);
    std::optional<ToastId> first, second;
    std::vector<ToastDismissReason> reasons;
    view.update([&](ToastView& model, Context<ToastView>& context) {
        model.queue().on_dismiss([&](const Toast&, ToastDismissReason reason) { reasons.push_back(reason); });
        first = model.push("First", ToastSeverity::info, std::nullopt, true, context);
        second = model.push("Second", ToastSeverity::error, std::nullopt, false, context);
        assert(!model.push("Rejected", ToastSeverity::info, std::nullopt, true, context));
    });
    assert(first && second);
    const auto old_key = view.model().dismiss_key(*first);
    const auto other_key = view.model().dismiss_key(*second);
    auto lookup = view.model().accessibility(1);
    auto other = div();
    other.id(other_key);
    assert(!lookup(other));
    Scene scene;
    std::string error;
    assert(view.draw(scene, {0, 0, 400, 160}, error));
    assert(view.focus(old_key));
    view.update([&](ToastView& model, Context<ToastView>& context) {
        assert(model.dismiss(*first, context, ToastDismissReason::action));
        assert(!model.dismiss(*second, context, ToastDismissReason::action));
    });
    assert(reasons.size() == 1 && reasons[0] == ToastDismissReason::action);
    assert(view.draw(scene, {0, 0, 400, 160}, error));
    assert(!view.focus(old_key));
    std::optional<ToastId> third;
    view.update([&](ToastView& model, Context<ToastView>& context) {
        third = model.push("Third", ToastSeverity::warning, std::nullopt, true, context);
    });
    assert(third && *third != *first && *third != *second);
    assert(view.draw(scene, {0, 0, 400, 160}, error));
    assert(view.focus(view.model().dismiss_key(*third)));
}

void real_stack_layout_typed_actions_keyboard_and_complete_accessibility() {
    View<ToastView> view(std::in_place,"status",3);
    Scene scene; std::string error;
    assert(view.draw(scene,{0,0,440,200},error));
    assert(view.dispatch_action(Action::of(ToastEnqueue{"Build complete",ToastSeverity::success,100ms,true})).handled);
    assert(view.dispatch_action(Action::of(ToastEnqueue{"Indexing",ToastSeverity::info,{},false})).handled);
    scene.clear(); assert(view.draw(scene,{0,0,440,200},error));
    const auto first=view.model().queue().items().front().id;
    const auto message=view.tree()->bounds(view.model().item_key(first)+"/message");
    const auto dismiss=view.tree()->bounds(view.model().dismiss_key(first));
    assert(message && dismiss && message->x+message->width<=dismiss->x);
    assert(message->height==dismiss->height && message->y==dismiss->y);
    auto queue=view.model().shared_queue();
    unsigned repaints{};
    auto stack=ToastStackElement("ax",queue).on_changed(
        [&](const ToastChanged&,EventContext&) { ++repaints; });
    const auto root=stack.render();
    ElementTree tree(root); tree.arrange({0,0,440,200});
    auto snapshot=build_element_accessibility(root,tree,stack.accessibility(100));
    const auto* text=snapshot.tree.find(102);
    assert(text && text->role==AccessibilityRole::Label && text->label=="Success: Build complete");
    assert(std::holds_alternative<std::monostate>(
        dispatch_element_accessibility_action(tree,snapshot,AccessibilityActivate{103})));
    assert(!queue->find(first) && repaints==1);
    view.update([](ToastView&,Context<ToastView>& cx) { cx.notify(); });
    scene.clear(); assert(view.draw(scene,{0,0,440,200},error));
    const auto nondismiss=queue->items().front().id;
    assert(!view.dispatch_action(Action::of(ToastDismiss{nondismiss})).handled);
    assert(view.dispatch_action(Action::of(ToastEnqueue{"Temporary",ToastSeverity::warning,10ms,true})).handled);
    scene.clear(); assert(view.draw(scene,{0,0,440,200},error));
    const auto temporary=queue->items().back().id;
    assert(view.focus(view.model().dismiss_key(temporary)));
    assert(view.dispatch(KeyEvent{Key::enter,true}).handled);
    scene.clear(); assert(view.draw(scene,{0,0,440,200},error));
    assert(!queue->find(temporary) && queue->find(nondismiss));
    assert(view.tree()->focused_id()=="status");
    assert(view.dispatch_action(Action::of(ToastEnqueue{"Expires",ToastSeverity::info,10ms,true})).handled);
    scene.clear(); assert(view.draw(scene,{0,0,440,200},error));
    assert(view.dispatch_action(Action::of(ToastElapsed{10ms})).handled);
    assert(queue->items().size()==1);
    assert(view.dispatch_action(Action::of(ToastClear{})).handled && queue->empty());
}

} // namespace

int main() {
    queue_lifecycle();
    expiration_and_callbacks();
    invalid_inputs();
    layout_and_snapshot();
    view_lifecycle();
    dismiss_and_identity();
    real_stack_layout_typed_actions_keyboard_and_complete_accessibility();
}
