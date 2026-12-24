// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/ipc_service.hpp>

#include <algorithm>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>

namespace cx::tensor::ipc {
namespace {
using namespace ::cx::ipc;
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::milliseconds;

std::unexpected<ServiceError> failure(Fault fault) {
    return std::unexpected(ServiceError{fault});
}

std::unexpected<ServiceError> transport_failure(const ::cx::ipc::Error& error) {
    return std::unexpected(ServiceError{error});
}

bool valid_timeout(Milliseconds timeout) {
    return timeout > Milliseconds{0} && timeout <= Milliseconds{300000};
}

capnp::PayloadLimits effective_limits(const ServiceOptions& options) {
    auto limits = options.payload;
    limits.max_message_bytes = std::min({limits.max_message_bytes,
        options.frames.max_payload,
        static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())});
    return limits;
}

bool fits_payload(std::size_t size, const ServiceOptions& options) {
    return size <= effective_limits(options).max_message_bytes;
}

class Budget {
    Clock::time_point deadline_;
    std::stop_token stop_;
public:
    Budget(Milliseconds timeout, std::stop_token stop)
        : deadline_(Clock::now() + timeout), stop_(stop) {}

    ServiceResult<Milliseconds> remaining() const {
        if (stop_.stop_requested()) return failure(Fault::cancelled);
        const auto now = Clock::now();
        if (now >= deadline_) return failure(Fault::deadline);
        return std::chrono::ceil<Milliseconds>(deadline_ - now);
    }
};

Frame error_frame(std::uint64_t id, Fault fault, const ServiceOptions& options) {
    const auto value = static_cast<std::byte>(fault);
    // A zero payload budget cannot carry a typed fault. The empty error frame
    // still signals failure and is accepted as a generic remote error.
    ::cx::Buffer payload;
    if (fits_payload(1, options))
        payload = ::cx::Buffer::copy(std::span<const std::byte>(&value, 1));
    return Frame{FrameKind::error, PayloadFormat::bytes, id, std::move(payload)};
}

ServiceResult<void> send_frame(MessageStream& stream, const Frame& frame,
                              const Budget& budget, std::stop_token stop) {
    auto left = budget.remaining();
    if (!left) return std::unexpected(left.error());
    auto sent = stream.send_for(frame, *left, stop);
    if (!sent) return transport_failure(sent.error());
    return {};
}

ServiceResult<Frame> receive_frame(MessageStream& stream, const Budget& budget,
                                   std::stop_token stop) {
    auto left = budget.remaining();
    if (!left) return std::unexpected(left.error());
    auto received = stream.receive_for(*left, stop);
    if (!received) return transport_failure(received.error());
    if (!*received) return failure(Fault::unexpected_eof);
    return std::move(**received);
}

bool known_fault(std::uint8_t value) {
    return value >= static_cast<std::uint8_t>(Fault::invalid_id) &&
           value <= static_cast<std::uint8_t>(Fault::encoding_failed);
}
} // namespace

ServiceResult<Frame> dispatch_tensor_frame(
    const Frame& request, const TensorService& service, ServiceOptions options,
    std::stop_token stop) {
    if (request.kind != FrameKind::request) return failure(Fault::wrong_kind);
    if (request.id == 0) return failure(Fault::invalid_id);
    auto reject = [&](Fault fault) -> ServiceResult<Frame> {
        return error_frame(request.id, fault, options);
    };
    if (stop.stop_requested()) return reject(Fault::cancelled);
    if (request.format != PayloadFormat::capnp) return reject(Fault::wrong_format);
    if (!fits_payload(request.payload.size(), options)) return reject(Fault::payload_limit);

    const auto limits = effective_limits(options);
    auto input = capnp::decode_payload(request.payload.bytes(), limits);
    if (!input || input->dtype() != DType::f32) return reject(Fault::invalid_payload);
    if (stop.stop_requested()) return reject(Fault::cancelled);

    Result<Tensor> output = std::visit([&](const auto& operation) -> Result<Tensor> {
        using Operation = std::decay_t<decltype(operation)>;
        if constexpr (std::is_same_v<Operation, ActivationOp>) {
            switch (operation) {
                case ActivationOp::sigmoid:
                case ActivationOp::silu:
                case ActivationOp::gelu:
                case ActivationOp::tanh:
                    return activate(input->view(), operation, limits.max_storage_bytes);
            }
            return std::unexpected(::cx::tensor::Error{ErrorCode::unsupported, "unsupported activation"});
        } else if constexpr (std::is_same_v<Operation, SoftmaxAxis>) {
            return softmax(input->view(), operation.axis);
        } else {
            switch (operation.op) {
                case ReduceOp::sum:
                case ReduceOp::mean:
                case ReduceOp::maximum:
                case ReduceOp::minimum:
                    return reduce(input->view(), operation.op, operation.axis, operation.keep_dims);
            }
            return std::unexpected(::cx::tensor::Error{ErrorCode::unsupported, "unsupported reduction"});
        }
    }, service.operation());
    if (stop.stop_requested()) return reject(Fault::cancelled);
    if (!output) return reject(Fault::operation_failed);
    auto encoded = capnp::encode_payload(output->view(), limits);
    if (!encoded) return reject(Fault::encoding_failed);
    if (stop.stop_requested()) return reject(Fault::cancelled);
    if (!fits_payload(encoded->size(), options)) return reject(Fault::payload_limit);
    return Frame{FrameKind::response, PayloadFormat::capnp, request.id, std::move(*encoded)};
}

ServiceResult<Tensor> accept_tensor_response(
    const Frame& response, std::uint64_t expected_id, ServiceOptions options) {
    if (expected_id == 0) return failure(Fault::invalid_id);
    if (response.id != expected_id) return failure(Fault::wrong_id);
    if (!fits_payload(response.payload.size(), options)) return failure(Fault::payload_limit);
    if (response.kind == FrameKind::error) {
        if (response.format != PayloadFormat::bytes) return failure(Fault::wrong_format);
        const auto bytes = response.payload.bytes();
        if (bytes.empty()) return failure(Fault::remote_error);
        if (bytes.size() != 1) return failure(Fault::wrong_format);
        const auto value = std::to_integer<std::uint8_t>(bytes[0]);
        if (!known_fault(value)) return failure(Fault::wrong_format);
        return std::unexpected(ServiceError{RemoteFault{static_cast<Fault>(value)}});
    }
    if (response.kind != FrameKind::response) return failure(Fault::wrong_kind);
    if (response.format != PayloadFormat::capnp) return failure(Fault::wrong_format);
    auto decoded = capnp::decode_payload(response.payload.bytes(), effective_limits(options));
    if (!decoded || decoded->dtype() != DType::f32) return failure(Fault::invalid_payload);
    return std::move(*decoded);
}

ServiceResult<void> serve_tensor_once(
    MessageStream& stream, const TensorService& service, ServiceOptions options,
    std::stop_token stop) {
    if (!valid_timeout(options.timeout)) return failure(Fault::invalid_timeout);
    Budget budget{options.timeout, stop};
    auto request = receive_frame(stream, budget, stop);
    if (!request) return std::unexpected(request.error());
    auto left = budget.remaining();
    if (!left) return std::unexpected(left.error());
    auto response = dispatch_tensor_frame(*request, service, options, stop);
    if (!response) return std::unexpected(response.error());
    return send_frame(stream, *response, budget, stop);
}

ServiceResult<Tensor> call_tensor_once(
    MessageStream& stream, std::uint64_t id, TensorView request,
    ServiceOptions options, std::stop_token stop) {
    if (!valid_timeout(options.timeout)) return failure(Fault::invalid_timeout);
    if (id == 0) return failure(Fault::invalid_id);
    Budget budget{options.timeout, stop};
    auto left = budget.remaining();
    if (!left) return std::unexpected(left.error());
    auto encoded = capnp::encode_payload(request, effective_limits(options));
    if (!encoded) return failure(Fault::encoding_failed);
    if (!fits_payload(encoded->size(), options)) return failure(Fault::payload_limit);
    Frame frame{FrameKind::request, PayloadFormat::capnp, id, std::move(*encoded)};
    auto sent = send_frame(stream, frame, budget, stop);
    if (!sent) return std::unexpected(sent.error());
    auto response = receive_frame(stream, budget, stop);
    if (!response) return std::unexpected(response.error());
    left = budget.remaining();
    if (!left) return std::unexpected(left.error());
    auto result = accept_tensor_response(*response, id, options);
    left = budget.remaining();
    if (!left) return std::unexpected(left.error());
    return result;
}

} // namespace cx::tensor::ipc
