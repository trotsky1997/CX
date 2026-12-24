// SPDX-License-Identifier: Apache-2.0
#include "cx/ipc/local_request_context.hpp"

#include <cassert>
#include <chrono>
#include <optional>
#include <stop_token>
#include <utility>
#include <vector>

namespace {
using namespace cx::ipc;
using Context = LocalRequestContext;
using Status = Context::Status;
using State = Context::State;
using namespace std::chrono_literals;

BatchRequest make_request() {
    BatchRequest request{};
    request.timeout = 500ms;
    return request;
}

void cancelled_before_execution() {
    bool called = false;
    Context context([&](std::vector<BatchRequest>, auto, auto, auto, auto) {
        called = true;
        return PipelineResult{};
    });
    assert(context.state() == State::ready);
    context.cancel();
    auto result = context.execute(make_request(), Context::Clock::now() + 1s);
    assert(result.status == Status::cancelled);
    assert(!result.id && !result.reply && !called);
    assert(context.state() == State::finished);
    assert(context.execute(make_request(), Context::Clock::now() + 1s).status == Status::already_used);
}

void expired_and_invalid_deadlines() {
    bool called = false;
    auto mock = [&](std::vector<BatchRequest>, auto, auto, auto, auto) {
        called = true;
        return PipelineResult{};
    };
    Context expired(mock);
    assert(expired.execute(make_request(), Context::Clock::now()).status == Status::deadline);
    Context invalid(mock);
    auto request = make_request();
    request.timeout = 0ms;
    assert(invalid.execute(std::move(request), Context::Clock::now() + 1s).status == Status::invalid_timeout);
    Context cleanup(mock);
    assert(cleanup.execute(make_request(), Context::Clock::now() + 1s, {}, -1ms).status == Status::invalid_timeout);
    assert(!called);
}

void local_exchange_propagates_cancellation_and_id() {
    std::stop_source external;
    Context context([&](std::vector<BatchRequest> requests, auto deadline,
                        std::stop_token stop, auto cleanup, auto limit) {
        assert(requests.size() == 1 && requests.front().timeout == 500ms);
        assert(deadline > 0ms && deadline <= 2s);
        assert(cleanup == 17ms && limit == 3);
        assert(!stop.stop_requested());
        external.request_stop();
        assert(stop.stop_requested());
        PipelineResult result;
        result.failure = PipelineFailure::stopped;
        result.cancellation_failed = true;
        result.replies.push_back({42, std::nullopt});
        return result;
    });
    auto result = context.execute(make_request(), Context::Clock::now() + 2s,
                                  external.get_token(), 17ms, 3);
    assert(result.status == Status::cancelled && result.cancellation_failed);
    assert(result.id && *result.id == 42 && !result.reply);
    assert(context.state() == State::finished && !result.complete());
}

void local_cancel_during_exchange() {
    Context* active = nullptr;
    Context context([&](std::vector<BatchRequest>, auto, std::stop_token stop, auto, auto) {
        assert(active->state() == State::running);
        active->cancel();
        assert(stop.stop_requested());
        PipelineResult result;
        result.failure = PipelineFailure::stopped;
        return result;
    });
    active = &context;
    auto result = context.execute(make_request(), Context::Clock::now() + 1s);
    assert(result.status == Status::cancelled);
    assert(context.state() == State::finished);
}

void local_reply_and_missing_reply() {
    Context success([](std::vector<BatchRequest>, auto, auto, auto, auto) {
        PipelineResult result;
        result.replies.push_back({7, Frame{}});
        result.notifications.push_back(Frame{});
        return result;
    });
    auto result = success.execute(make_request(), Context::Clock::now() + 1s);
    assert(result.complete() && result.id && *result.id == 7 && result.reply);
    assert(result.notifications.size() == 1);

    Context missing([](std::vector<BatchRequest>, auto, auto, auto, auto) {
        PipelineResult result;
        result.replies.push_back({8, std::nullopt});
        return result;
    });
    auto absent = missing.execute(make_request(), Context::Clock::now() + 1s);
    assert(absent.status == Status::missing_reply && !absent.complete());
    assert(absent.id && *absent.id == 8);
}

void local_failure_mapping() {
    const std::pair<PipelineFailure, Status> cases[] = {
        {PipelineFailure::invalid_timeout, Status::invalid_timeout},
        {PipelineFailure::deadline, Status::deadline},
        {PipelineFailure::request_timeout, Status::request_timeout},
        {PipelineFailure::submit_failed, Status::submit_failed},
        {PipelineFailure::pump_failed, Status::pump_failed},
        {PipelineFailure::unexpected_reply, Status::unexpected_reply},
        {PipelineFailure::missing_reply, Status::missing_reply},
        {PipelineFailure::notification_limit, Status::notification_limit},
        {PipelineFailure::cancel_failed, Status::cancel_failed}
    };
    for (const auto& [failure, expected] : cases) {
        Context context([failure](std::vector<BatchRequest>, auto, auto, auto, auto) {
            PipelineResult result;
            result.failure = failure;
            return result;
        });
        auto result = context.execute(make_request(), Context::Clock::now() + 1s);
        assert(result.status == expected && !result.complete());
    }
}

} // namespace

// Invoke from the project's unit-test entry point.
void test_ipc_local_request_context() {
    cancelled_before_execution();
    expired_and_invalid_deadlines();
    local_exchange_propagates_cancellation_and_id();
    local_cancel_during_exchange();
    local_reply_and_missing_reply();
    local_failure_mapping();
}

int main() { test_ipc_local_request_context(); }
