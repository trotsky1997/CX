#include "support/cx/gpui/dispatcher.hpp"

#include <cassert>
#include <stdexcept>
#include <thread>
#include <vector>

int main() {
    using cx::gpui::Dispatcher;

    // Cross-thread producer, bounded capacity, and FIFO owner execution.
    Dispatcher dispatcher(2);
    std::vector<int> values;
    std::thread producer([&] {
        assert(dispatcher.post([&] { values.push_back(1); }));
        assert(dispatcher.post([&] { values.push_back(2); }));
        assert(!dispatcher.post([&] { values.push_back(3); }));
    });
    producer.join();
    assert(dispatcher.is_owner());
    assert(dispatcher.pending() == 2);
    assert(dispatcher.run_pending(1) == 1);
    assert((values == std::vector<int>{1}));
    assert(dispatcher.run_pending(10) == 1);
    assert((values == std::vector<int>{1, 2}));

    // Reentrant post is accepted and can execute in the same drain call.
    Dispatcher reentrant(3);
    std::vector<int> reentered;
    assert(reentrant.post([&] {
        reentered.push_back(1);
        assert(reentrant.post([&] { reentered.push_back(2); }));
    }));
    assert(reentrant.run_pending(2) == 2);
    assert((reentered == std::vector<int>{1, 2}));

    // Throwing removes only the failing job; later accepted work remains usable.
    Dispatcher failures(3);
    int completed = 0;
    assert(failures.post([] { throw std::runtime_error("job failure"); }));
    assert(failures.post([&] { ++completed; }));
    bool threw = false;
    try {
        failures.run_pending(2);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
    assert(failures.pending() == 1);
    assert(failures.run_pending(1) == 1);
    assert(completed == 1);

    // Closing rejects new work but accepted jobs can still be drained.
    Dispatcher closing(2);
    int drained = 0;
    assert(closing.post([&] { ++drained; }));
    closing.close();
    closing.close();
    assert(!closing.post([&] { ++drained; }));
    assert(closing.pending() == 1);
    assert(closing.run_pending(2) == 1);
    assert(drained == 1);
    assert(closing.pending() == 0);

    // Owner-only execution guard reports a logic_error from another thread.
    Dispatcher guarded(1);
    bool guarded_threw = false;
    std::thread wrong_thread([&] {
        try {
            guarded.run_pending(1);
        } catch (const std::logic_error&) {
            guarded_threw = true;
        }
    });
    wrong_thread.join();
    assert(guarded_threw);

    return 0;
}
