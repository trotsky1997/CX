#pragma once

#include <cstddef>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <deque>

namespace cx::gpui {

// A bounded, header-only queue for work posted to the thread that constructs it.
// Dispatcher never creates or wakes an operating-system thread. Producers may
// call post() from any thread; the owner must call run_pending() to execute work.
//
// close() rejects future posts but preserves already accepted jobs. The owner
// may drain those jobs with run_pending(); destruction does not execute them.
// There is no blocking wait to wake: callers that need a UI wakeup must arrange
// that separately. Destroy the dispatcher only after producers have stopped
// using it, and on the owner thread if owner-affine cleanup is required.
class Dispatcher {
public:
    using Job = std::function<void()>;

    explicit Dispatcher(std::size_t maximum_pending)
        : owner_(std::this_thread::get_id()), maximum_pending_(maximum_pending) {
        if (maximum_pending_ == 0) {
            throw std::invalid_argument("Dispatcher capacity must be greater than zero");
        }
    }

    Dispatcher(const Dispatcher&) = delete;
    Dispatcher& operator=(const Dispatcher&) = delete;
    Dispatcher(Dispatcher&&) = delete;
    Dispatcher& operator=(Dispatcher&&) = delete;

    // Accepts a non-empty job if the dispatcher is open and has capacity.
    // Returns false for an empty job, a closed dispatcher, or a full queue.
    bool post(Job job) {
        if (!job) {
            return false;
        }
        std::lock_guard lock(mutex_);
        if (closed_ || jobs_.size() >= maximum_pending_) {
            return false;
        }
        jobs_.push_back(std::move(job));
        return true;
    }

    // Executes up to limit jobs in FIFO order. Jobs run without the queue mutex
    // held. A job posted reentrantly is appended to the queue and may run in
    // this same call if the limit has not been reached. If a job throws, that
    // job is removed, the exception propagates, and all remaining jobs stay
    // queued and usable by a later call.
    std::size_t run_pending(std::size_t limit) {
        require_owner();
        std::size_t executed = 0;
        while (executed < limit) {
            Job job;
            {
                std::lock_guard lock(mutex_);
                if (jobs_.empty()) {
                    break;
                }
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            ++executed;
            job();
        }
        return executed;
    }

    bool is_owner() const noexcept {
        return std::this_thread::get_id() == owner_;
    }

    // Idempotently rejects all subsequent posts. Accepted jobs remain available
    // for owner-driven draining; close() does not run or discard them.
    void close() {
        std::lock_guard lock(mutex_);
        closed_ = true;
    }

    std::size_t pending() const {
        std::lock_guard lock(mutex_);
        return jobs_.size();
    }

private:
    void require_owner() const {
        if (!is_owner()) {
            throw std::logic_error("Dispatcher::run_pending must run on its owner thread");
        }
    }

    const std::thread::id owner_;
    const std::size_t maximum_pending_;
    mutable std::mutex mutex_;
    std::deque<Job> jobs_;
    bool closed_ = false;
};

} // namespace cx::gpui
