#include "../support/cx/gpui/frame_scheduler.hpp"

#include <cassert>
#include <chrono>
#include <optional>

using cx::gpui::FrameScheduler;
using namespace std::chrono_literals;

int main() {
    const auto epoch = FrameScheduler::TimePoint{};
    FrameScheduler scheduler;

    assert(scheduler.next_wake(epoch) == std::nullopt);
    scheduler.request_redraw();
    assert(scheduler.generation() == 1);
    assert(scheduler.next_wake(epoch) == epoch);

    auto first = scheduler.begin_frame(epoch);
    assert(first && first->generation == 1);
    assert(!scheduler.begin_frame(epoch));
    scheduler.request_redraw(); // Reentrant invalidation during rendering.
    assert(scheduler.complete(*first, true));
    assert(scheduler.generation() == 2);
    assert(scheduler.next_wake(epoch) == epoch);

    auto second = scheduler.begin_frame(epoch);
    assert(second && second->generation == 2);
    assert(scheduler.complete(*second, false));
    assert(scheduler.next_wake(epoch) == epoch); // Failure is retryable.
    auto retry = scheduler.begin_frame(epoch);
    assert(retry && retry->generation == 2);
    assert(scheduler.complete(*retry, true));
    assert(!scheduler.next_wake(epoch));

    scheduler.set_animation_deadline(epoch + 10ms);
    assert(scheduler.next_wake(epoch) == epoch + 10ms);
    assert(!scheduler.begin_frame(epoch + 9ms));
    auto animated = scheduler.begin_frame(epoch + 10ms);
    assert(animated);
    assert(!scheduler.next_wake(epoch + 10ms)); // No polling during a frame.
    assert(scheduler.complete(*animated, true));
    assert(!scheduler.next_wake(epoch + 10ms));

    // A deadline-only frame restores its consumed deadline on failure,
    // but must not replace a newer deadline installed by the caller.
    scheduler.set_animation_deadline(epoch + 20ms);
    auto failed_animation = scheduler.begin_frame(epoch + 20ms);
    assert(failed_animation);
    assert(scheduler.complete(*failed_animation, false));
    assert(scheduler.next_wake(epoch + 20ms) == epoch + 20ms);
    auto animation_retry = scheduler.begin_frame(epoch + 20ms);
    assert(animation_retry && *animation_retry != *failed_animation);
    assert(!scheduler.complete(*failed_animation, true));
    scheduler.set_animation_deadline(epoch + 30ms);
    assert(scheduler.complete(*animation_retry, false));
    assert(scheduler.next_wake(epoch + 20ms) == epoch + 30ms);
    assert(!scheduler.begin_frame(epoch + 29ms));
    auto replacement = scheduler.begin_frame(epoch + 30ms);
    assert(replacement);
    scheduler.cancel();
    assert(!scheduler.complete(*replacement, true));
    assert(scheduler.next_wake(epoch + 30ms) == epoch + 30ms);
    auto replacement_retry = scheduler.begin_frame(epoch + 30ms);
    assert(replacement_retry && scheduler.complete(*replacement_retry, true));
    assert(!scheduler.next_wake(epoch + 30ms));

    scheduler.request_redraw();
    auto canceled = scheduler.begin_frame(epoch + 31ms);
    assert(canceled);
    scheduler.cancel();
    assert(!scheduler.complete(*canceled, true)); // Canceled ticket is stale.
    auto after_cancel = scheduler.begin_frame(epoch + 31ms);
    assert(after_cancel);
    scheduler.close();
    assert(scheduler.closed());
    assert(!scheduler.complete(*after_cancel, true));
    assert(!scheduler.begin_frame(epoch + 32ms));
    assert(!scheduler.next_wake(epoch + 32ms));
}
