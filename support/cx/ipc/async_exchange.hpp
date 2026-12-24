// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/ipc/frame.hpp>
#include <cx/async/executor.hpp>
#include <chrono>
#include <future>
#include <stop_token>

namespace cx::ipc {

struct ExchangeOptions {
    std::chrono::milliseconds timeout{30000};
    ConnectOptions connect{};
    FrameLimits limits{};
};

using ExchangeFuture = std::future<Result<Frame>>;
using ExchangeSubmitResult = ::cx::Result<ExchangeFuture, ::cx::async::ExecutorError>;

// Submits one local request and awaits its matching response or error frame.
// The overall timeout includes time spent in the executor queue. A remote
// application error is returned as an error-kind Frame with its owned payload.
[[nodiscard]] ExchangeSubmitResult try_submit_exchange(
    ::cx::async::Executor& executor, Endpoint endpoint, Frame request,
    ExchangeOptions options = {}, std::stop_token stop = {});

} // namespace cx::ipc
