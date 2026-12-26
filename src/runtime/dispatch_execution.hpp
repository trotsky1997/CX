// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxrt.hpp"
#include "dispatch_counter.hpp"
#include "dispatch_worker_profile.hpp"

namespace cxrt::detail {
// Internal single-TU state shared by jobs() and the actual worker callback.
// Constant initialization avoids a hidden dynamic static guard. The frame
// owns all borrowed state through successful joins; no detached worker.
static constinit thread_local bool dispatch_running = false;
struct DispatchActive {
    bool previous = dispatch_running;
    DispatchActive() noexcept {
        // SAFETY: thread-local state belongs to this thread only.
        [[cx::unsafe("global")]] { dispatch_running = true; }
    }
    ~DispatchActive() noexcept {
        // SAFETY: restore only this thread's original state on any exit.
        [[cx::unsafe("global")]] { dispatch_running = previous; }
    }
};

static inline bool resolve_serial_dispatch_budget(std::uint64_t count,
        std::int32_t requested,std::uint64_t& result) noexcept {
    if (count < 2 || (dispatch_running && requested <= 0)) {
        result = count ? 1 : 0;
        return true;
    }
    return false;
}

struct DispatchFrame {
    const std::uint64_t count;
    const Task action;
    void* const context;
    DispatchCounter next;
    DispatchCounter failed;
};

// The same actual callback loop serves the caller, each Native worker,
// and the explicit maintenance build. No callback can unwind through a
// worker entry. Scalar fields are immutable and the owner keeps context.
static inline void run_dispatch_worker(void* argument) noexcept {
    auto& frame = *static_cast<DispatchFrame*>(argument);
    DispatchActive guard;
    while (frame.failed.load_acquire() == frame.count) {
        std::uint64_t i = 0;
        if (!try_claim(frame.next, frame.count, i))
            return;
        try {
            int result = 0;
            // SAFETY: the enclosing dispatch validated the nonempty action;
            // caller keeps context alive and allows concurrent callbacks.
            [[cx::unsafe("indirect_call")]] { result = frame.action(frame.context, i); }
            if (!result)
                continue;
        } catch (...) {
            // A foreign client must never unwind through worker entry.
        }
        record_failure(frame.failed, i);
        return;
    }
}

// Internal validated call: public dispatch checks nonempty null action
// before measuring or launching, and computes the actual budget in jobs().
static inline DispatchResult run_dispatch_frame(std::uint64_t count,
        std::uint64_t budget,Task action,void* context) {
    DispatchFrame frame{count,action,context,DispatchCounter{0},DispatchCounter{count}};
#if CXRT_NATIVE_WORKERS
    {
        DispatchWorkers workers;
        for (std::uint64_t i = 1; i < budget; ++i) {
            if (frame.next.load_relaxed() == count ||
                frame.failed.load_acquire() != count)
                break;
            // A refused launch creates no unowned child. Already accepted
            // workers and the caller finish the same batch without retry.
            if (!workers.try_start(&run_dispatch_worker,&frame))
                break;
        }
        run_dispatch_worker(&frame);
        // Retain frame storage until each real unique owner is reclaimed;
        // do not return or detach after an unsuccessful join.
        if (!workers.join_all())
            __builtin_trap();
    }
#else
    {
        std::vector<std::jthread> workers;
        for (std::uint64_t i = 1; i < budget; ++i) {
            if (frame.next.load_relaxed() == count ||
                frame.failed.load_acquire() != count)
                break;
            try {
                workers.emplace_back(&run_dispatch_worker,&frame);
            } catch (...) {
                // Explicit Hosted maintenance seed keeps existing behavior.
                break;
            }
        }
        run_dispatch_worker(&frame);
    }
#endif
    const auto index = frame.failed.load_acquire();
    if (index != count)
        return std::unexpected(DispatchError{DispatchFailure::callback_failed,index});
    return count;
}
} // namespace cxrt::detail
