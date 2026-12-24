// SPDX-License-Identifier: Apache-2.0

#include "cx/net/deadline_io.hpp"

#include <algorithm>
#include <chrono>
#include <string>

namespace cx::net {
namespace {
using Clock = std::chrono::steady_clock;
constexpr auto quantum = std::chrono::milliseconds(20);

DeadlineIoResult terminal(DeadlineIoStatus status, std::size_t transferred) {
    return {status, transferred, std::nullopt};
}

DeadlineIoResult failed(const NetError& error, std::size_t transferred) {
    return {DeadlineIoStatus::error, transferred, error};
}

std::chrono::milliseconds remaining_timeout(Clock::time_point deadline) {
    const auto now = Clock::now();
    if (now >= deadline) return std::chrono::milliseconds::zero();
    const auto remaining = deadline - now;
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(remaining);
    if (ms < remaining) ++ms;
    return std::min(quantum, ms);
}
} // namespace

DeadlineIoResult read_exact_until(TcpStream& stream, MutableBytes destination,
                                  Clock::time_point deadline, std::stop_token stop) {
    std::size_t transferred = 0;
    while (transferred < destination.size()) {
        if (stop.stop_requested()) return terminal(DeadlineIoStatus::cancelled, transferred);
        const auto timeout = remaining_timeout(deadline);
        if (timeout == std::chrono::milliseconds::zero())
            return terminal(DeadlineIoStatus::timeout, transferred);
        auto set = stream.set_read_timeout(timeout);
        if (!set) return failed(set.error(), transferred);
        auto read = stream.read_some(destination.subspan(transferred));
        if (!read) {
            if (stop.stop_requested()) return terminal(DeadlineIoStatus::cancelled, transferred);
            if (Clock::now() >= deadline) return terminal(DeadlineIoStatus::timeout, transferred);
            return failed(read.error(), transferred);
        }
        const auto count = read.value().count;
        if (count == 0) return terminal(DeadlineIoStatus::eof, transferred);
        transferred += count;
    }
    return terminal(DeadlineIoStatus::complete, transferred);
}

DeadlineIoResult write_all_until(TcpStream& stream, Bytes source,
                                 Clock::time_point deadline, std::stop_token stop) {
    std::size_t transferred = 0;
    while (transferred < source.size()) {
        if (stop.stop_requested()) return terminal(DeadlineIoStatus::cancelled, transferred);
        const auto timeout = remaining_timeout(deadline);
        if (timeout == std::chrono::milliseconds::zero())
            return terminal(DeadlineIoStatus::timeout, transferred);
        auto set = stream.set_write_timeout(timeout);
        if (!set) return failed(set.error(), transferred);
        auto written = stream.write_some(source.subspan(transferred));
        if (!written) {
            if (stop.stop_requested()) return terminal(DeadlineIoStatus::cancelled, transferred);
            if (Clock::now() >= deadline) return terminal(DeadlineIoStatus::timeout, transferred);
            return failed(written.error(), transferred);
        }
        if (written.value() == 0) {
            return failed(NetError{"zero_write", "write_some", 0}, transferred);
        }
        transferred += written.value();
    }
    return terminal(DeadlineIoStatus::complete, transferred);
}

} // namespace cx::net
