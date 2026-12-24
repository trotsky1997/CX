// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/capnp_service.hpp>

#include <algorithm>
#include <limits>
#include <utility>

namespace cx::ipc {
namespace {
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::milliseconds;

auto fault(ServiceFault code) { return std::unexpected(ServiceError{code}); }
auto transport(const Error& error) { return std::unexpected(ServiceError{error}); }
auto service(const capnp_rpc::Error& error) { return std::unexpected(ServiceError{error}); }

bool fits(std::size_t size, FrameLimits limits) {
    return size <= limits.max_payload && size <= std::numeric_limits<std::uint32_t>::max();
}

class Budget {
    Clock::time_point end_;
    std::stop_token stop_;
public:
    Budget(Milliseconds timeout, std::stop_token stop)
        : end_(Clock::now() + std::clamp(timeout, Milliseconds{0}, Milliseconds{300000})), stop_(stop) {}
    ServiceResult<Milliseconds> remaining() const {
        if (stop_.stop_requested()) return fault(ServiceFault::cancelled);
        const auto now = Clock::now();
        if (now >= end_) return fault(ServiceFault::deadline);
        return std::chrono::ceil<Milliseconds>(end_ - now);
    }
};

bool valid_timeout(Milliseconds timeout) {
    return timeout > Milliseconds{0} && timeout <= Milliseconds{300000};
}

ServiceResult<void> send_frame(MessageStream& stream, const Frame& frame,
                               const Budget& budget, std::stop_token stop) {
    auto left = budget.remaining();
    if (!left) return std::unexpected(left.error());
    auto sent = stream.send_for(frame, *left, stop);
    if (!sent) return transport(sent.error());
    return {};
}

ServiceResult<Frame> receive_frame(MessageStream& stream, const Budget& budget,
                                    std::stop_token stop) {
    auto left = budget.remaining();
    if (!left) return std::unexpected(left.error());
    auto received = stream.receive_for(*left, stop);
    if (!received) return transport(received.error());
    if (!*received) return fault(ServiceFault::unexpected_eof);
    return std::move(**received);
}

ServiceResult<void> check_request(const Frame& frame, FrameLimits limits) {
    if (frame.kind != FrameKind::request) return fault(ServiceFault::wrong_kind);
    if (frame.id == 0) return fault(ServiceFault::invalid_id);
    if (frame.format != PayloadFormat::capnp || !fits(frame.payload.size(), limits))
        return fault(ServiceFault::wrong_format);
    return {};
}
} // namespace

ServiceResult<Frame> dispatch_capnp_frame(
    const Frame& request, const capnp_rpc::LocalDispatcher& dispatcher,
    CapnpServiceBinding binding, FrameLimits limits, std::stop_token stop) {
    auto valid = check_request(request, limits);
    if (!valid) return std::unexpected(valid.error());
    if (stop.stop_requested()) return fault(ServiceFault::cancelled);
    auto result = dispatcher.dispatch(binding.capability, binding.interface_id,
                                      binding.method_id, request.payload.bytes(), stop);
    if (stop.stop_requested()) return fault(ServiceFault::cancelled);
    if (!result) return service(result.error());
    if (!fits(result->size(), limits)) return fault(ServiceFault::wrong_format);
    return Frame{FrameKind::response, PayloadFormat::capnp, request.id, std::move(*result)};
}

ServiceResult<::cx::Buffer> accept_capnp_response(
    Frame response, std::uint64_t expected_id, FrameLimits limits) {
    if (expected_id == 0) return fault(ServiceFault::invalid_id);
    if (response.id != expected_id) return fault(ServiceFault::wrong_id);
    if (response.kind == FrameKind::error) {
        if (response.format != PayloadFormat::bytes || response.payload.size() != 0)
            return fault(ServiceFault::wrong_format);
        return fault(ServiceFault::remote_error);
    }
    if (response.kind != FrameKind::response) return fault(ServiceFault::wrong_kind);
    if (response.format != PayloadFormat::capnp || !fits(response.payload.size(), limits))
        return fault(ServiceFault::wrong_format);
    return std::move(response.payload);
}

ServiceResult<void> serve_capnp_once(
    MessageStream& stream, const capnp_rpc::LocalDispatcher& dispatcher,
    CapnpServiceBinding binding, ServiceOptions options, std::stop_token stop) {
    if (!valid_timeout(options.timeout)) return fault(ServiceFault::invalid_timeout);
    Budget budget{options.timeout, stop};
    auto request = receive_frame(stream, budget, stop);
    if (!request) return std::unexpected(request.error());
    auto result = dispatch_capnp_frame(*request, dispatcher, binding, options.frames, stop);
    auto left = budget.remaining();
    if (!left) return std::unexpected(left.error());
    if (!result) {
        // Empty error frames deliberately omit local diagnostics.
        if (request->kind == FrameKind::request && request->id != 0) {
            Frame error{FrameKind::error, PayloadFormat::bytes, request->id, {}};
            auto sent = send_frame(stream, error, budget, stop);
            if (!sent) return std::unexpected(sent.error());
        }
        return std::unexpected(result.error());
    }
    return send_frame(stream, *result, budget, stop);
}

ServiceResult<::cx::Buffer> call_capnp_once(
    MessageStream& stream, std::uint64_t id, ::cx::Bytes request,
    ServiceOptions options, std::stop_token stop) {
    if (!valid_timeout(options.timeout)) return fault(ServiceFault::invalid_timeout);
    if (id == 0) return fault(ServiceFault::invalid_id);
    if (!fits(request.size(), options.frames)) return fault(ServiceFault::wrong_format);
    Budget budget{options.timeout, stop};
    Frame frame{FrameKind::request, PayloadFormat::capnp, id, ::cx::Buffer::copy(request)};
    auto sent = send_frame(stream, frame, budget, stop);
    if (!sent) return std::unexpected(sent.error());
    auto response = receive_frame(stream, budget, stop);
    if (!response) return std::unexpected(response.error());
    auto left = budget.remaining();
    if (!left) return std::unexpected(left.error());
    return accept_capnp_response(std::move(*response), id, options.frames);
}

} // namespace cx::ipc
