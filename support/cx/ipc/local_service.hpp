// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/ipc/endpoint.hpp>
#include <cx/async/executor.hpp>
#include <chrono>
#include <cstddef>
#include <functional>
#include <stop_token>
#include <vector>

namespace cx::ipc {

using ServiceClock = std::chrono::steady_clock;
using ConnectionHandler = std::function<Result<void>(
    Connection&, std::stop_token, ServiceClock::time_point)>;

struct LocalServiceOptions {
    std::size_t max_accepted = 16;
    std::size_t max_in_flight = 4;
    ServiceClock::time_point deadline = ServiceClock::now() + std::chrono::seconds(30);
};

enum class ServiceExit { limit, stopped, deadline, failure };

struct LocalServiceReport {
    ServiceExit exit = ServiceExit::limit;
    std::size_t accepted = 0;
    std::size_t completed = 0;
    std::vector<Error> errors;
};

// Takes ownership of an application-created listener. Create it with
// ListenOptions::same_user enabled. The executor must outlive this call.
// Handlers may run concurrently and must be thread-safe and finite. They own
// access to their connection for the duration of the call and must honor the
// stop token and deadline, using bounded I/O such as read_some_for().
// On return the listener and all accepted connections have been closed and
// all submitted work has completed. Handler failures are recorded in errors.
[[nodiscard]] Result<LocalServiceReport> serve_local(
    Listener listener, ::cx::async::Executor& executor,
    ConnectionHandler handler, LocalServiceOptions options = {},
    std::stop_token stop = {});

} // namespace cx::ipc
