// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <chrono>
#include <concepts>
#include <expected>
#include <limits>
#include <string>
#if defined(__STDC_HOSTED__) && !__STDC_HOSTED__
#include <cx/native_platform_linux.hpp>
#endif

namespace cx::services {
struct ClockError {
    std::string message;
};
using WallReading = std::expected<std::chrono::system_clock::time_point, ClockError>;
using MonotonicReading = std::expected<std::chrono::steady_clock::time_point, ClockError>;

// Deadline users only need the monotonic capability.
template<class C>
concept MonotonicClock = requires(C &clock) {
    { clock.monotonic_now() } -> std::same_as<MonotonicReading>;
};
template<class C>
concept ObservationClock = MonotonicClock<C> && requires(C &clock) {
    { clock.wall_now() } -> std::same_as<WallReading>;
};

// Check before subtracting signed clock representations, including
// controlled clocks whose epoch may lie between the two observations.
inline std::expected<std::chrono::steady_clock::duration, ClockError>
elapsed(std::chrono::steady_clock::time_point start, std::chrono::steady_clock::time_point stop) {
    if (stop < start)
        return std::unexpected(ClockError{"monotonic clock moved backwards"});
    using Rep = std::chrono::steady_clock::rep;
    auto first = start.time_since_epoch().count();
    if (first < 0 && stop.time_since_epoch().count() > std::numeric_limits<Rep>::max() + first)
        return std::unexpected(ClockError{"observation duration is out of range"});
    return stop - start;
}

struct SystemClock {
    [[nodiscard]] MonotonicReading monotonic_now() const {
        using Clock = std::chrono::steady_clock;
#if defined(__STDC_HOSTED__) && !__STDC_HOSTED__
        // The Native standard clock traps on a failed syscall. Preserve the
        // same range check while exposing the failure to the command.
        unsigned long long ticks;
        if (!native::read_monotonic_ns(ticks) ||
            ticks > static_cast<unsigned long long>(std::numeric_limits<Clock::rep>::max()))
            return std::unexpected(ClockError{"monotonic clock read failed"});
        return Clock::time_point(std::chrono::nanoseconds(static_cast<Clock::rep>(ticks)));
#else
        return Clock::now();
#endif
    }
    [[nodiscard]] WallReading wall_now() const {
        using Clock = std::chrono::system_clock;
#if defined(__STDC_HOSTED__) && !__STDC_HOSTED__
        unsigned long long ticks;
        if (!native::read_realtime_ns(ticks) ||
            ticks > static_cast<unsigned long long>(std::numeric_limits<Clock::rep>::max()))
            return std::unexpected(ClockError{"wall clock read failed"});
        return Clock::time_point(std::chrono::nanoseconds(static_cast<Clock::rep>(ticks)));
#else
        return Clock::now();
#endif
    }
};
} // namespace cx::services
