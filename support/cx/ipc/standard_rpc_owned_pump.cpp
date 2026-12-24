// SPDX-License-Identifier: Apache-2.0
#include "standard_rpc_owned_pump.hpp"

#include <utility>

namespace cx::ipc {
namespace {

StandardRpcPumpResult transport_status(const Error& error) {
    using Status = StandardRpcPumpResult::Status;
    if (error.code == ErrorCode::timeout) return {Status::timeout, {}};
    if (error.code == ErrorCode::interrupted) return {Status::canceled, {}};
    if (error.code == ErrorCode::closed) return {Status::closed, {}};
    return {Status::source_error, error.message};
}

}

Result<StandardRpcPumpResult> pump_standard_rpc_once(
    CapnpStandardTransport& transport,
    ::cx::model::capnp::rpc::standard::StandardServer& server,
    std::chrono::milliseconds timeout, std::stop_token stop) {
    auto message = transport.receive(timeout, stop);
    if (!message) {
        auto status = transport_status(message.error());
        if (status.status == StandardRpcPumpResult::Status::source_error)
            return std::unexpected(message.error());
        return status;
    }
    auto received = server.receive(*message, stop);
    if (!received) return StandardRpcPumpResult{
        StandardRpcPumpResult::Status::source_error, "StandardServer rejected the message"};
    return StandardRpcPumpResult{StandardRpcPumpResult::Status::processed, {}};
}

Result<StandardRpcPumpResult> pump_standard_rpc_once(
    CapnpStandardTransport& transport,
    ::cx::model::capnp::rpc::standard::StandardClient& client,
    std::chrono::milliseconds timeout, std::stop_token stop) {
    auto message = transport.receive(timeout, stop);
    if (!message) {
        auto status = transport_status(message.error());
        if (status.status == StandardRpcPumpResult::Status::source_error)
            return std::unexpected(message.error());
        return status;
    }
    auto received = client.receive(std::move(*message));
    if (!received) return StandardRpcPumpResult{
        StandardRpcPumpResult::Status::source_error, received.error().reason};
    return StandardRpcPumpResult{StandardRpcPumpResult::Status::processed, {}};
}

} // namespace cx::ipc
