#include <cassert>
#include <coroutine>
#include <memory>
#include <string>
#include <utility>

#include <iostream>
#include <stdexcept>
#ifdef CX_CORE_MODULE_SIDE
import cx.async;
#else
#include <cx/async.hpp>
#endif

namespace {
using namespace cx::async;

Task<void> observe(AsyncOnce<int, std::string>& once,
                   std::shared_ptr<const int>& output,
                   bool& failed) {
    auto result = co_await once.wait();
    if (result) {
        output = *result;
    } else {
        failed = true;
    }
}

Task<void> observe_error(AsyncOnce<int, std::string>& once,
                         std::string& output,
                         bool& failed) {
    auto result = co_await once.wait();
    if (result) {
        failed = true;
    } else if (result.error().has_error()) {
        output = result.error().error();
    } else {
        failed = true;
    }
}

void test_value_shared_by_waiters() {
    AsyncOnce<int, std::string> once;
    auto producer = once.producer();
    std::shared_ptr<const int> first;
    std::shared_ptr<const int> second;
    bool first_failed = false;
    bool second_failed = false;
    auto a = observe(once, first, first_failed);
    auto b = observe(once, second, second_failed);
    a.start();
    b.start();
    assert(!a.done() && !b.done());
    assert(producer.set_value(42));
    assert(a.done() && b.done());
    assert(!first_failed && !second_failed);
    assert(first && second && *first == 42 && *second == 42);
    assert(first == second);
    assert(!producer.set_value(7));
}

void test_error_reaches_waiter() {
    AsyncOnce<int, std::string> once;
    auto producer = once.producer();
    std::string error;
    bool failed = false;
    auto task = observe_error(once, error, failed);
    task.start();
    assert(producer.set_error("producer failed"));
    assert(task.done());
    assert(!failed && error == "producer failed");
}

void test_cancellation_reaches_waiter() {
    AsyncOnce<int, std::string> once;
    auto producer = once.producer();
    std::string error;
    bool failed = false;
    auto task = observe_error(once, error, failed);
    task.start();
    assert(producer.cancel());
    assert(task.done());
    assert(failed);
}

void test_abandoned_producer_settles_waiter() {
    AsyncOnce<int, std::string> once;
    std::string error;
    bool failed = false;
    auto task = observe_error(once, error, failed);
    task.start();
    {
        auto producer = once.producer();
    }
    assert(task.done());
    assert(failed);
}
Task<void> observe_reason(AsyncOnce<int, std::string>& once,
                          AsyncOnceErrorCode& reason, bool& has_error) {
    const auto result = co_await once.wait();
    assert(!result);
    reason = result.error().code();
    has_error = result.error().has_error();
}

void test_producer_move_assignment_resolves_previous_owner() {
    AsyncOnce<int, std::string> old_once;
    AsyncOnce<int, std::string> new_once;
    auto producer = old_once.producer();
    auto incoming = new_once.producer();

    AsyncOnceErrorCode old_reason = AsyncOnceErrorCode::cancelled;
    bool old_has_error = true;
    auto old_wait = observe_reason(old_once, old_reason, old_has_error);
    old_wait.start();
    std::shared_ptr<const int> observed;
    bool failed = false;
    auto new_wait = observe(new_once, observed, failed);
    new_wait.start();
    assert(!old_wait.done() && !new_wait.done());

    // Replacing the sole producer settles only the old result. Ownership of
    // the new result transfers, and no second producer may reissue it.
    producer = std::move(incoming);
    assert(old_wait.done());
    assert(old_reason == AsyncOnceErrorCode::producer_abandoned && !old_has_error);
    assert(!new_wait.done());
    assert(incoming.finished() && !incoming.cancel());
    assert(old_once.producer().finished());
    assert(new_once.producer().finished());

    assert(producer.set_value(19));
    assert(new_wait.done() && !failed && observed && *observed == 19);
    AsyncOnceErrorCode late_reason = AsyncOnceErrorCode::cancelled;
    bool late_has_error = true;
    auto late = observe_reason(old_once, late_reason, late_has_error);
    late.start();
    assert(late.done() && late_reason == AsyncOnceErrorCode::producer_abandoned);
    assert(!late_has_error);
    std::shared_ptr<const int> late_value;
    bool late_failed = false;
    auto late_success = observe(new_once, late_value, late_failed);
    late_success.start();
    assert(late_success.done() && !late_failed && late_value == observed);
}
struct InjectedError {
    int code;
    static inline int moves = 0;
    static inline int fail_at = 0;
    explicit InjectedError(int n) : code(n) {}
    InjectedError(const InjectedError&) = default;
    InjectedError(InjectedError&& other) : code(other.code) {
        if (++moves == fail_at) throw std::runtime_error("injected error move");
    }
};

void test_retry_after_failed_error_publication() {
    // Discover the last actual move in successful publication (the move
    // into shared result storage), without relying on elision counts.
    InjectedError::moves=0;
    {
        AsyncOnce<int, InjectedError> sample;
        auto producer=sample.producer();
        assert(producer.set_error(InjectedError(7)));
    }
    const int storage_move=InjectedError::moves;
    assert(storage_move>0);
    AsyncOnce<int, InjectedError> once;
    auto producer=once.producer();
    int resumes=0;
    auto wait = [&]() -> Task<void> {
        auto result=co_await once.wait();
        assert(!result && result.error().code()==AsyncOnceErrorCode::cancelled);
        ++resumes;
    };
    auto observer=wait();
    observer.start();
    InjectedError::moves=0;
    InjectedError::fail_at=storage_move;
    bool failed=false;
    try { (void)producer.set_error(InjectedError(7)); }
    catch (const std::runtime_error&) { failed=true; }
    InjectedError::fail_at=0;
    assert(failed && !producer.finished() && !observer.done() && resumes==0);
    assert(producer.cancel());
    assert(observer.done() && resumes==1 && producer.finished());
    std::cout << "TRACE AsyncOnce injected_storage_move=" << storage_move
              << " exception=" << failed << " retry_cancel_resumes=" << resumes << '\n';
}

struct FrameProbe {
    int& live;
    explicit FrameProbe(int& n) : live(n) { ++live; }
    ~FrameProbe() { --live; }
};

void test_real_waiter_lifetimes() {
    int live=0, resumes=0, destroyed_resumes=0;
    std::shared_ptr<const std::unique_ptr<int>> kept, second;
    {
        AsyncOnce<std::unique_ptr<int>, std::string> once;
        auto producer=once.producer();
        assert(once.producer().finished());
        auto wait = [&](auto& result, int& count)->Task<void> {
            FrameProbe frame(live);
            auto value=co_await once.wait();
            assert(value && **value && ***value==42);
            result=*value;
            ++count;
            assert(producer.finished() && !producer.cancel());
        };
        auto abandoned=wait(kept,destroyed_resumes);
        auto first=wait(kept,resumes);
        auto surviving=wait(second,resumes);
        abandoned.start(); first.start(); surviving.start();
        assert(live==3);
        abandoned=Task<void>{};
        assert(live==2 && destroyed_resumes==0);
        assert(producer.set_value(std::make_unique<int>(42)));
        assert(first.done() && surviving.done() && resumes==2 && live==0);
        assert(kept==second && kept.use_count()>=2);
    }
    assert(kept && second && **kept==42 && **second==42);
    std::cout << "TRACE AsyncOnce live_before_abandon=3 live_after_abandon=2 resumes="
              << resumes << " abandoned_resumes=" << destroyed_resumes << " remaining_frames=" << live
              << " owned_value=" << **kept << '\n';

    AsyncOnce<int, std::string> cancelled;
    auto producer=cancelled.producer();
    int cancelled_resumes=0;
    auto wait_cancel=[&]() -> Task<void> {
        FrameProbe frame(live);
        auto result=co_await cancelled.wait();
        assert(!result && result.error().code()==AsyncOnceErrorCode::cancelled && !result.error().has_error());
        ++cancelled_resumes;
    };
    auto a=wait_cancel(); auto b=wait_cancel();
    a.start(); b.start();
    assert(live==2);
    // EventLoop posts the producer operation on this same consumer thread.
    EventLoop loop;
    assert(loop.post([&] {
        assert(live==2 && producer.cancel());
    }));
    auto step=loop.run_one();
    assert(step && *step && a.done() && b.done() && cancelled_resumes==2 && live==0);
    auto late=wait_cancel(); late.start();
    assert(late.done() && cancelled_resumes==3 && live==0);
    std::cout << "TRACE AsyncOnce cancel_pending=2 cancel_resumes=" << cancelled_resumes
              << " remaining_frames=" << live << '\n';
}
} // namespace

int main() {
    test_value_shared_by_waiters();
    test_error_reaches_waiter();
    test_cancellation_reaches_waiter();
    test_abandoned_producer_settles_waiter();
    test_producer_move_assignment_resolves_previous_owner();
    test_retry_after_failed_error_publication();
    test_real_waiter_lifetimes();
}
