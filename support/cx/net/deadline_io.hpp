#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_NET_BUILDING_MODULE
#include "cx/net/tcp.hpp"
#endif

#include <chrono>
#include <cstddef>
#include <optional>
#include <span>
#include <stop_token>

namespace cx::net {

enum class DeadlineIoStatus { complete, eof, timeout, cancelled, error };

struct DeadlineIoResult {
    DeadlineIoStatus status = DeadlineIoStatus::complete;
    std::size_t transferred = 0;
    std::optional<NetError> error;

    [[nodiscard]] bool complete() const noexcept {
        return status == DeadlineIoStatus::complete;
    }
};

// Each call sets the stream's native timeout to a bounded polling quantum.
// The prior timeout is not restored because TcpStream exposes no timeout query;
// after return, the stream retains the last timeout set by this helper.
// The stream remains owned by the caller and is never closed by these functions.
[[nodiscard]] DeadlineIoResult read_exact_until(
    TcpStream& stream, MutableBytes destination,
    std::chrono::steady_clock::time_point deadline,
    std::stop_token stop = {});

[[nodiscard]] DeadlineIoResult write_all_until(
    TcpStream& stream, Bytes source,
    std::chrono::steady_clock::time_point deadline,
    std::stop_token stop = {});

} // namespace cx::net
