// SPDX-License-Identifier: Apache-2.0
#include "cxrt.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdio>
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
        auto *file = std::fopen(path, "r");
        if (!file)
            return false;
        unsigned long long n = 0;
        bool ok = std::fscanf(file, "%llu", &n) == 1;
        std::fclose(file);
        if (ok)
            value = n;
        return ok;
    };
    uint64_t cap = 0, used = 0;
    if (read_limit("/sys/fs/cgroup/memory.max", cap)) {
        read_limit("/sys/fs/cgroup/memory.current", used);
        limits.memory = std::min(limits.memory, cap - std::min(cap, used));
    }
    if (auto *file = std::fopen("/sys/fs/cgroup/cpu.max", "r")) {
        unsigned long long quota = 0, period = 0;
        if (std::fscanf(file, "%llu %llu", &quota, &period) == 2) {
            limits.quota = quota;
            limits.period = period;
        }
        std::fclose(file);
    }
}
#endif

Limits measure() noexcept {
    Limits limits{std::max(1u, std::thread::hardware_concurrency()), 4096 * mib, 0, 0};
#ifdef _WIN32
    MEMORYSTATUSEX state{};
    state.dwLength = sizeof(state);
    if (GlobalMemoryStatusEx(&state))
        limits.memory = state.ullAvailPhys;
    DWORD_PTR process = 0, system = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &process, &system) && process)
        limits.processors = std::min<uint64_t>(limits.processors, std::popcount(process));
#else
    auto pages = ::sysconf(_SC_PHYS_PAGES), size = ::sysconf(_SC_PAGESIZE);
    if (pages > 0 && size > 0)
        limits.memory = static_cast<uint64_t>(pages) * size;
    cpu_set_t affinity;
    if (::sched_getaffinity(0, sizeof affinity, &affinity) == 0)
        limits.processors = std::min<uint64_t>(limits.processors, CPU_COUNT(&affinity));
    cgroup_limits(limits);
#endif
    return limits;
}

struct Active {
    bool previous = running;
    Active() { running = true; }
    ~Active() { running = previous; }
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
    if (requested > 0)
        return std::min(count, static_cast<uint64_t>(requested));
    return std::min(count, automatic_jobs(measure()));
}

uint64_t dispatch(uint64_t count, std::int32_t requested, Task action, void *context) {
    const auto budget = jobs(count, requested);
    std::atomic<uint64_t> next{0}, failed{count};
    auto run = [&] {
        Active guard;
        while (failed.load(std::memory_order_acquire) == count) {
            auto i = next.load(std::memory_order_relaxed);
            do {
                if (i == count)
                    return;
            } while (!next.compare_exchange_weak(i, i + 1, std::memory_order_relaxed));
            try {
                if (!action(context, i))
                    continue;
            } catch (...) {
                // A foreign C++ client must never unwind through a worker.
            }
            auto first = failed.load(std::memory_order_relaxed);
            while (i < first && !failed.compare_exchange_weak(first, i, std::memory_order_release,
                                                              std::memory_order_relaxed)) {}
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
    return failed.load(std::memory_order_acquire);
}
} // namespace cxrt
