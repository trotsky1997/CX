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

    scheduler.request_redraw();
    auto canceled = scheduler.begin_frame(epoch + 11ms);
    assert(canceled);
    scheduler.cancel();
    assert(!scheduler.complete(*canceled, true)); // Canceled ticket is stale.
    auto after_cancel = scheduler.begin_frame(epoch + 11ms);
    assert(after_cancel);
    scheduler.close();
    assert(scheduler.closed());
    assert(!scheduler.complete(*after_cancel, true));
    assert(!scheduler.begin_frame(epoch + 12ms));
    assert(!scheduler.next_wake(epoch + 12ms));
}
