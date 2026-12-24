// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_local_rpc.hpp>

#include <chrono>
#include <expected>
#include <span>
#include <stop_token>
#include <vector>

namespace cx::model::capnp::rpc {

struct LocalRpcRequest {
    CapabilityId capability;
    std::uint64_t interface_id = 0;
    std::uint16_t method_id = 0;
    ::cx::Buffer parameters;
};

using LocalRpcOutcome = std::expected<::cx::Buffer, Error>;

// Collects results while the caller pumps the local session. A deadline or
// stop request cancels submitted questions that have not yet been consumed.
// Since pump() invokes local capabilities synchronously, deadline and stop
// checks take effect between pump calls, not during a capability call.
[[nodiscard]] std::vector<LocalRpcOutcome> collect_local_rpc(
    LocalRpcSession& session,
    std::span<LocalRpcRequest> requests,
    std::chrono::steady_clock::time_point deadline,
    std::stop_token stop = {},
    std::size_t max_outstanding = 16);

} // namespace cx::model::capnp::rpc
