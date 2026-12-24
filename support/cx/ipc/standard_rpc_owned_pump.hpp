// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/ipc/capnp_standard_transport.hpp>
#include <cx/model/capnp_rpc_standard_client.hpp>
#include <cx/model/capnp_rpc_standard_dispatch.hpp>

#include <chrono>
#include <stop_token>
#include <string>

namespace cx::ipc {

// Result of consuming at most one decoded message. Transport failures retain
// their original Error; failures from the RPC endpoint are reported as source_error.
struct StandardRpcPumpResult {
    enum class Status { processed, timeout, canceled, closed, source_error };
    Status status = Status::processed;
    std::string source_reason;
};

// Performs one bounded receive and delivers the decoded message to a caller-owned
// standard RPC endpoint. The caller remains responsible for the transport,
// endpoint, and endpoint Send callback (normally one that calls transport.send).
[[nodiscard]] Result<StandardRpcPumpResult> pump_standard_rpc_once(
    CapnpStandardTransport&, ::cx::model::capnp::rpc::standard::StandardServer&,
    std::chrono::milliseconds timeout, std::stop_token = {});

[[nodiscard]] Result<StandardRpcPumpResult> pump_standard_rpc_once(
    CapnpStandardTransport&, ::cx::model::capnp::rpc::standard::StandardClient&,
    std::chrono::milliseconds timeout, std::stop_token = {});

} // namespace cx::ipc
