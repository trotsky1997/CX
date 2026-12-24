// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/async/loop.hpp>
#include <cx/async/task.hpp>

#include <chrono>
#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <stop_token>
#include <type_traits>
#include <utility>

namespace cx::api {

// Each dispatch owns its loop and runs the handler on the dispatching thread.
// The handler must yield cooperatively and use the supplied stop token for
// cancellable operations. Blocking code cannot be interrupted by this adapter.
struct AsyncHandlerOptions {
    std::chrono::milliseconds timeout{1000};
    std::size_t max_callbacks = 1024;
    std::size_t max_cancellation_callbacks = 64;
    cx::async::LoopConfig loop_config{};
};

using AsyncHandler = std::function<cx::async::Task<cx::http::Response>(
    const RequestContext&, cx::async::EventLoop&, std::stop_token)>;

// A local request cancellation (including service stop) returns 503 and
// wakes the dispatch loop. The callback budget counts run_one calls, including the deadline timer if
// dispatched. Exhaustion before completion returns 504. Cancellation draining
// has a separate budget and may execute other already-ready loop callbacks.
// Handlers must not retain request references or arrange external resumptions
// of coroutine frames. Socket I/O remains subject to the surrounding server.
[[nodiscard]] std::expected<void, AppError> add_async(
    App& app, RouteSpec spec, AsyncHandler handler, AsyncHandlerOptions options = {});

// Support move-only handlers while keeping App's registered handler copyable.
template<class F>
    requires (!std::same_as<std::remove_cvref_t<F>, AsyncHandler> &&
              std::is_invocable_r_v<cx::async::Task<cx::http::Response>,
                  std::decay_t<F>&, const RequestContext&,
                  cx::async::EventLoop&, std::stop_token>)
[[nodiscard]] std::expected<void, AppError> add_async(
    App& app, RouteSpec spec, F&& handler, AsyncHandlerOptions options = {}) {
    auto callable = std::make_shared<std::decay_t<F>>(std::forward<F>(handler));
    AsyncHandler erased = [callable](const RequestContext& context,
                                     cx::async::EventLoop& loop,
                                     std::stop_token token) {
        return std::invoke(*callable, context, loop, token);
    };
    return add_async(app, std::move(spec), std::move(erased), options);
}

} // namespace cx::api
