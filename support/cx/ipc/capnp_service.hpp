// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/ipc/frame.hpp>
#include <cx/model/capnp_dispatch.hpp>
#include <chrono>
#include <cstdint>
#include <expected>
#include <stop_token>
#include <variant>

namespace cx::ipc {

namespace capnp_rpc = ::cx::model::capnp::rpc;

// Supplied by the application. No method identity is carried on the wire.
struct CapnpServiceBinding {
    capnp_rpc::CapabilityId capability;
    std::uint64_t interface_id;
    std::uint16_t method_id;
};

enum class ServiceFault {
    invalid_timeout, cancelled, deadline, unexpected_eof, wrong_kind,
    wrong_id, wrong_format, invalid_id, remote_error, codec
};
using ServiceError = std::variant<Error, capnp_rpc::Error, ServiceFault>;
template<class T> using ServiceResult = std::expected<T, ServiceError>;

// A finite budget for the entire call, including synchronous dispatch.
// Dispatch must cooperate with cancellation. A running handler cannot be preempted.
struct ServiceOptions {
    std::chrono::milliseconds timeout{5000};
    FrameLimits frames{};
};

// CXIP application framing only. This is not the standard Cap'n Proto RPC protocol.
// The dispatcher and its capability table must outlive serve_capnp_once().
// The caller owns the stream and confines its use to one thread.
// Both operations consume at most one request and one response.
ServiceResult<void> serve_capnp_once(
    MessageStream&, const capnp_rpc::LocalDispatcher&, CapnpServiceBinding,
    ServiceOptions = {}, std::stop_token = {});

// IDs must be nonzero. The caller supplies a Cap'n Proto encoded message.
ServiceResult<::cx::Buffer> call_capnp_once(
    MessageStream&, std::uint64_t id, ::cx::Bytes request,
    ServiceOptions = {}, std::stop_token = {});

// Frame-level helpers also support applications that already own decoded frames.
ServiceResult<Frame> dispatch_capnp_frame(
    const Frame&, const capnp_rpc::LocalDispatcher&, CapnpServiceBinding,
    FrameLimits = {}, std::stop_token = {});
ServiceResult<::cx::Buffer> accept_capnp_response(
    Frame, std::uint64_t expected_id, FrameLimits = {});

} // namespace cx::ipc
