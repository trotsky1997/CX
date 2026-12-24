// SPDX-License-Identifier: Apache-2.0
#include "local_request_context.hpp"

#include <stdexcept>
#include <utility>

namespace cx::ipc {
namespace {

LocalRequestContext::Status completion_status(PipelineFailure failure) noexcept {
    using Status = LocalRequestContext::Status;
    switch (failure) {
    case PipelineFailure::none: return Status::completed;
    case PipelineFailure::invalid_timeout: return Status::invalid_timeout;
    case PipelineFailure::stopped: return Status::cancelled;
    case PipelineFailure::deadline: return Status::deadline;
    case PipelineFailure::request_timeout: return Status::request_timeout;
    case PipelineFailure::submit_failed: return Status::submit_failed;
    case PipelineFailure::pump_failed: return Status::pump_failed;
    case PipelineFailure::unexpected_reply: return Status::unexpected_reply;
    case PipelineFailure::missing_reply: return Status::missing_reply;
    case PipelineFailure::notification_limit: return Status::notification_limit;
    case PipelineFailure::cancel_failed: return Status::cancel_failed;
    }
    return Status::pump_failed;
}

} // namespace

LocalRequestContext::LocalRequestContext(RequestPipelineContext& pipeline)
    : exchange_([&pipeline](std::vector<BatchRequest> requests, Milliseconds deadline,
                            std::stop_token stop, Milliseconds cleanup, std::size_t limit) {
          return pipeline.exchange(std::move(requests), deadline, stop, cleanup, limit);
      }) {}

LocalRequestContext::LocalRequestContext(Exchange exchange)
    : exchange_(std::move(exchange)) {
    if (!exchange_) throw std::invalid_argument("local request exchange is empty");
}

void LocalRequestContext::cancel() noexcept {
    stop_.request_stop();
}

bool LocalRequestContext::stop_requested() const noexcept {
    return stop_.stop_requested();
}

LocalRequestContext::State LocalRequestContext::state() const noexcept {
    return state_.load(std::memory_order_acquire);
}

LocalRequestContext::Completion LocalRequestContext::execute(
    BatchRequest request, Clock::time_point deadline, std::stop_token stop,
    Milliseconds cancel_timeout, std::size_t max_notifications) {
    Completion result;
    auto expected = State::ready;
    if (!state_.compare_exchange_strong(expected, State::running,
                                         std::memory_order_acq_rel)) {
        result.status = Status::already_used;
        return result;
    }
    struct Finish {
        std::atomic<State>& state;
        ~Finish() { state.store(State::finished, std::memory_order_release); }
    } finish{state_};

    std::stop_callback forward_stop(stop, [this] { cancel(); });
    if (stop_.stop_requested()) {
        result.status = Status::cancelled;
        return result;
    }
    if (request.timeout <= Milliseconds::zero() || cancel_timeout < Milliseconds::zero()) {
        result.status = Status::invalid_timeout;
        return result;
    }

    std::vector<BatchRequest> requests;
    requests.push_back(std::move(request));
    const auto now = Clock::now();
    if (deadline <= now) {
        result.status = Status::deadline;
        return result;
    }
    // Round up so a positive sub-millisecond interval remains usable by the
    // millisecond pipeline API.
    const auto remaining = std::chrono::ceil<Milliseconds>(deadline - now);
    auto pipeline = exchange_(std::move(requests), remaining, stop_.get_token(),
                              cancel_timeout, max_notifications);
    result.status = completion_status(pipeline.failure);
    result.cancellation_failed = pipeline.cancellation_failed;
    result.notifications = std::move(pipeline.notifications);
    if (!pipeline.replies.empty()) {
        result.id = pipeline.replies.front().id;
        result.reply = std::move(pipeline.replies.front().frame);
    }
    if (pipeline.replies.size() > 1 && result.status == Status::completed)
        result.status = Status::unexpected_reply;
    if (result.status == Status::completed && !result.reply)
        result.status = Status::missing_reply;
    if (result.status == Status::completed && result.cancellation_failed)
        result.status = Status::cancel_failed;
    return result;
}

} // namespace cx::ipc
