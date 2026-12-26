// SPDX-License-Identifier: Apache-2.0
#include "cxrt.hpp"
#include "../../support/cx/core/checked_integer_ops.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdio>
#include <stdexcept>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <sched.h>
#include <unistd.h>
#endif

namespace cxrt {
using std::uint64_t;
namespace {
constexpr uint64_t mib = 1024 * 1024;
thread_local bool running = false;

#ifndef _WIN32
void cgroup_limits(Limits &limits) noexcept {
    // Read the limits exposed by the current cgroup namespace. "max" and
    // unavailable controllers leave the other measurements unchanged.
    auto read_limit = [](const char *path, uint64_t &value) {
        std::FILE *file = nullptr;
        // The FILE handle stays in this scope and is closed after the read.
        // SAFETY: path is a literal below; this scope owns the returned handle.
        [[cx::unsafe("ffi")]] { file = std::fopen(path, "r"); }
        if (!file)
            return false;
        unsigned long long n = 0;
        bool ok = false;
        // n is initialized unsigned long long storage local to this read.
        // SAFETY: literal %llu matches n; its output pointer lives through the call.
        [[cx::unsafe("variadic")]] { ok = std::fscanf(file, "%llu", &n) == 1; }
        // SAFETY: this non-null handle is owned here and has not been closed.
        [[cx::unsafe("ffi")]] { std::fclose(file); }
        if (ok)
            value = n;
        return ok;
    };
    uint64_t cap = 0, used = 0;
    if (read_limit("/sys/fs/cgroup/memory.max", cap)) {
        read_limit("/sys/fs/cgroup/memory.current", used);
        limits.memory = std::min(limits.memory, cap - std::min(cap, used));
    }
    std::FILE *file = nullptr;
    // SAFETY: this fixed path is read-only; the handle is confined to this scope.
    [[cx::unsafe("ffi")]] { file = std::fopen("/sys/fs/cgroup/cpu.max", "r"); }
    if (file) {
        unsigned long long quota = 0, period = 0;
        bool ok = false;
        // SAFETY: both output types match the literal format and are initialized.
        [[cx::unsafe("variadic")]] { ok = std::fscanf(file, "%llu %llu", &quota, &period) == 2; }
        if (ok) {
            limits.quota = quota;
            limits.period = period;
        }
        // SAFETY: this is the sole close of the successfully opened handle.
        [[cx::unsafe("ffi")]] { std::fclose(file); }
    }
}
#endif

Limits measure() noexcept {
    Limits limits{std::max(1u, std::thread::hardware_concurrency()), 4096 * mib, 0, 0};
#ifdef _WIN32
    MEMORYSTATUSEX state{};
    state.dwLength = sizeof(state);
    BOOL measured = FALSE;
    // Fields are used only on API success.
    // SAFETY: initialized state has the required size and lives through this C query.
    [[cx::unsafe("ffi")]] { measured = GlobalMemoryStatusEx(&state); }
    if (measured)
        limits.memory = state.ullAvailPhys;
    DWORD_PTR process = 0, system = 0;
    BOOL affinity_ok = FALSE;
    // No ownership crosses this synchronous boundary.
    // SAFETY: borrowed pseudo-handle; both initialized output slots stay alive here.
    [[cx::unsafe("ffi")]] {
        affinity_ok = GetProcessAffinityMask(GetCurrentProcess(), &process, &system);
    }
    if (affinity_ok && process)
        limits.processors =
            std::min(limits.processors, static_cast<uint64_t>(std::popcount(process)));
#else
    long pages = 0, size = 0;
    // SAFETY: these read-only POSIX queries take fixed keys and return scalars.
    [[cx::unsafe("ffi")]] {
        pages = ::sysconf(_SC_PHYS_PAGES);
        size = ::sysconf(_SC_PAGESIZE);
    }
    if (pages > 0 && size > 0) {
        const auto page_count = cx::try_cast<uint64_t>(pages);
        const auto page_size = cx::try_cast<uint64_t>(size);
        if (page_count && page_size) {
            if (const auto bytes = cx::try_mul(*page_count, *page_size))
                limits.memory = *bytes;
        }
    }
    cpu_set_t affinity{};
    int affinity_result = -1, processors = 0;
    // The initialized set stays alive through both synchronous operations.
    // SAFETY: set storage matches its size; count only after API success.
    [[cx::unsafe("ffi")]] {
        affinity_result = ::sched_getaffinity(0, sizeof affinity, &affinity);
        if (affinity_result == 0)
            processors = CPU_COUNT(&affinity);
    }
    if (affinity_result == 0 && processors >= 0)
        limits.processors = std::min(limits.processors, static_cast<uint64_t>(processors));
    cgroup_limits(limits);
#endif
    return limits;
}

struct Active {
    bool previous = running;
    Active() {
        // Save and restore nested dispatch state on this thread.
        // SAFETY: running is thread_local and never shared with another worker.
        [[cx::unsafe("global")]] { running = true; }
    }
    ~Active() {
        // SAFETY: restore only this thread's saved flag, including on unwind.
        [[cx::unsafe("global")]] { running = previous; }
    }
};
} // namespace

uint64_t automatic_jobs(Limits limits) noexcept {
    if (limits.period && limits.quota) {
        auto cores = 1 + (limits.quota - 1) / limits.period;
        limits.processors = std::min(limits.processors, cores);
    }
    return std::max<uint64_t>(
        1, std::min<uint64_t>({limits.processors, limits.memory / (896 * mib), 32}));
}

uint64_t jobs(uint64_t count, std::int32_t requested) noexcept {
    if (count < 2 || (running && requested <= 0))
        return count ? 1 : 0;
    if (requested > 0) {
        if (const auto budget = cx::try_cast<uint64_t>(requested))
            return std::min(count, *budget);
        return 1;
    }
    return std::min(count, automatic_jobs(measure()));
}

DispatchResult dispatch_result(uint64_t count, std::int32_t requested, Task action, void *context) {
    if (count && !action)
        return std::unexpected(DispatchError{DispatchFailure::invalid_action, count});
    const auto budget = jobs(count, requested);
    std::atomic<uint64_t> next{0}, failed{count};
    // Only the two atomic counters are borrowed from this frame. Scalar
    // parameters are copied; all jthreads join before these counters expire.
    auto run = [count, action, context, &next, &failed] {
        Active guard;
        while (failed.load(std::memory_order_acquire) == count) {
            auto i = next.load(std::memory_order_relaxed);
            do {
                if (i == count)
                    return;
            } while (!next.compare_exchange_weak(i, i + 1, std::memory_order_relaxed));
            try {
                int result = 0;
                // A nonempty dispatch validated action; all workers join here.
                // SAFETY: caller keeps context alive and permits concurrent callbacks.
                [[cx::unsafe("indirect_call")]] { result = action(context, i); }
                if (!result)
                    continue;
            } catch (...) {
                // A foreign C++ client must never unwind through a worker.
            }
            auto first = failed.load(std::memory_order_relaxed);
            while (i < first && !failed.compare_exchange_weak(first, i, std::memory_order_release,
                                                              std::memory_order_relaxed)) {
            }
            return;
        }
    };
    {
        std::vector<std::jthread> workers;
        for (uint64_t i = 1; i < budget; ++i) {
            if (next.load(std::memory_order_relaxed) == count ||
                failed.load(std::memory_order_acquire) != count)
                break;
            try {
                workers.emplace_back(run);
            } catch (...) {
                // Existing workers and the caller can finish this batch under
                // thread or memory pressure. No partially run batch is retried.
                break;
            }
        }
        run();
    }
    const auto index = failed.load(std::memory_order_acquire);
    if (index != count)
        return std::unexpected(DispatchError{DispatchFailure::callback_failed, index});
    return count;
}

uint64_t dispatch(uint64_t count, std::int32_t requested, Task action, void *context) {
    auto result = dispatch_result(count, requested, action, context);
    if (result) return *result;
    if (result.error().kind == DispatchFailure::invalid_action)
        throw std::invalid_argument("cxrt dispatch requires a callback");
    return result.error().index;
}
} // namespace cxrt
