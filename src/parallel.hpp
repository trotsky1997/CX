#pragma once
#include <algorithm>
#include <atomic>
#include <exception>
#include <thread>
#include <vector>
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace cx {
inline size_t job_budget(size_t count, int requested) {
    if (requested > 0)
        return std::min(count, static_cast<size_t>(requested));
    auto threads = static_cast<size_t>(std::max(1u, std::thread::hardware_concurrency()));
#ifdef _WIN32
    MEMORYSTATUSEX state{};
    state.dwLength = sizeof(state);
    size_t memory = GlobalMemoryStatusEx(&state) ? static_cast<size_t>(state.ullAvailPhys)
                                                 : 4096ull * 1024 * 1024;
    DWORD_PTR process_mask = 0, system_mask = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask) && process_mask)
        threads = std::min<size_t>(threads, __builtin_popcountll(process_mask));
#else
    auto pages = ::sysconf(_SC_PHYS_PAGES), page_size = ::sysconf(_SC_PAGESIZE);
    size_t memory = (pages > 0 && page_size > 0) ? static_cast<size_t>(pages) * page_size
                                                 : 4096ull * 1024 * 1024;
    size_t cap = 0;
    if (std::ifstream("/sys/fs/cgroup/memory.max") >> cap)
        memory = std::min(memory, cap);
    size_t quota = 0, period = 0;
    if (std::ifstream("/sys/fs/cgroup/cpu.max") >> quota >> period && period)
        threads = std::min(threads, std::max<size_t>(1, (quota + period - 1) / period));
#endif
    return std::min(
        {count, threads, std::max<size_t>(1, memory / (896 * 1024 * 1024)), size_t(32)});
}
// Independent items only. Modules use dispatch_graph for dependency-ready scheduling.
template <class Action> void parallel_for(size_t count, int requested, Action action) {
    if (!count)
        return;
    size_t jobs = job_budget(count, requested);
    if (jobs == 1) {
        for (size_t i = 0; i < count; ++i)
            action(i);
        return;
    }
    std::vector<std::exception_ptr> errors(count);
    std::atomic<size_t> cursor = 0;
    std::atomic<bool> stop = false;
    {
        std::vector<std::jthread> threads;
        for (size_t t = 0; t < jobs; ++t)
            threads.emplace_back([&] {
                while (!stop.load()) {
                    auto i = cursor.fetch_add(1);
                    if (i >= count)
                        return;
                    try {
                        action(i);
                    } catch (...) {
                        errors[i] = std::current_exception();
                        stop = true;
                    }
                }
            });
    }
    for (const auto &error : errors)
        if (error)
            std::rethrow_exception(error);
}
} // namespace cx
