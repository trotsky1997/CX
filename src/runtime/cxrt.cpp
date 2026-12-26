// SPDX-License-Identifier: Apache-2.0
#include "cxrt.hpp"
#include "../../support/cx/core/checked_integer_ops.hpp"
#include <algorithm>
#include "dispatch_execution.hpp"
#include <cstdio>
#include <stdexcept>

#ifdef _WIN32
#include <bit>
#include <windows.h>
#else
#include "cgroup_limits.hpp"
#if CXRT_NATIVE_WORKERS
#include <cx/native_physical_memory.hpp>
#else
#include <sched.h> // explicit Hosted maintenance affinity query only
#include <unistd.h>
#endif
#endif

namespace cxrt {
using std::uint64_t;
namespace {
constexpr uint64_t mib = 1024 * 1024;

#ifndef _WIN32
void cgroup_limits(Limits &limits) noexcept {
    detail::apply_cgroup_limits(limits,
        "/sys/fs/cgroup/memory.max",
        "/sys/fs/cgroup/memory.current",
        "/sys/fs/cgroup/cpu.max");
}
#endif

Limits measure() noexcept {
    Limits limits{std::max(1u, detail::dispatch_hardware_concurrency()), 4096 * mib, 0, 0};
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
#if CXRT_NATIVE_WORKERS
    // Actual selected Linux query returns total usable memory bytes, or
    // zero on failure/overflow. Keep the original conservative default.
    if (const auto bytes = cxcrt_physical_memory_bytes())
        limits.memory = bytes;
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
#endif
#if !CXRT_NATIVE_WORKERS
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
#endif
    // The selected Native hardware provider already returns the actual
    // affinity-mask population (or zero on query refusal). Do not issue
    // a duplicate affinity syscall; the existing max(1, measured) above
    // remains the conservative lower bound.
    cgroup_limits(limits);
#endif
    return limits;
}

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
    uint64_t serial = 0;
    if (detail::resolve_serial_dispatch_budget(count, requested, serial))
        return serial;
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
    return detail::run_dispatch_frame(count, budget, action, context);
}

uint64_t dispatch(uint64_t count, std::int32_t requested, Task action, void *context) {
    auto result = dispatch_result(count, requested, action, context);
    if (result) return *result;
    if (result.error().kind == DispatchFailure::invalid_action)
        throw std::invalid_argument("cxrt dispatch requires a callback");
    return result.error().index;
}
} // namespace cxrt
