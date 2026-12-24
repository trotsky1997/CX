// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/ipc/frame.hpp>
#include <cx/tensor/activation.hpp>
#include <cx/tensor/capnp_payload.hpp>
#include <cx/tensor/nn.hpp>
#include <cx/tensor/reduce.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <stop_token>
#include <variant>

namespace cx::tensor::ipc {

struct SoftmaxAxis {
    std::size_t axis;
};

struct Reduction {
    ReduceOp op;
    std::optional<std::size_t> axis = std::nullopt;
    bool keep_dims = false;
};

// The application selects one operation locally. The wire carries no operation.
using UnaryOperation = std::variant<ActivationOp, SoftmaxAxis, Reduction>;

struct ServiceOptions {
    std::chrono::milliseconds timeout{5000};
    ::cx::ipc::FrameLimits frames{};
    capnp::PayloadLimits payload{};
};

// Error frames use bytes format and contain exactly one of these values.
enum class Fault : std::uint8_t {
    invalid_id = 1,
    wrong_kind = 2,
    wrong_format = 3,
    payload_limit = 4,
    invalid_payload = 5,
    operation_failed = 6,
    cancelled = 7,
    invalid_timeout = 8,
    deadline = 9,
    unexpected_eof = 10,
    wrong_id = 11,
    remote_error = 12,
    encoding_failed = 13
};

struct RemoteFault {
    Fault code;
};
using ServiceError = std::variant<Fault, RemoteFault, ::cx::ipc::Error, ::cx::tensor::Error>;
template<class T> using ServiceResult = std::expected<T, ServiceError>;

// Caller owns and serializes access to the stream. The operation is fixed for
// the lifetime of the service. Dispatch is synchronous and cannot preempt an
// operation already in progress.
class TensorService {
    UnaryOperation operation_;
public:
    explicit TensorService(UnaryOperation operation) : operation_(operation) {}
    const UnaryOperation& operation() const noexcept { return operation_; }
};

// Invalid kind or zero ID returns a local fault. For an identifiable request,
// validation and computation failures produce a correlated error frame.
ServiceResult<::cx::ipc::Frame> dispatch_tensor_frame(
    const ::cx::ipc::Frame&, const TensorService&, ServiceOptions = {},
    std::stop_token = {});

// Each call consumes at most one request or response. Timeout covers transport
// and checks around synchronous computation. No background work is started.
ServiceResult<void> serve_tensor_once(
    ::cx::ipc::MessageStream&, const TensorService&, ServiceOptions = {},
    std::stop_token = {});
ServiceResult<Tensor> call_tensor_once(
    ::cx::ipc::MessageStream&, std::uint64_t id, TensorView request,
    ServiceOptions = {}, std::stop_token = {});

ServiceResult<Tensor> accept_tensor_response(
    const ::cx::ipc::Frame&, std::uint64_t expected_id, ServiceOptions = {});

} // namespace cx::tensor::ipc
