// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/ipc/endpoint.hpp>
#include <cx/async/executor.hpp>
#include <chrono>
#include <future>
#include <memory>
#include <stop_token>

namespace cx::ipc {

class AsyncListener {
    struct State;
    std::shared_ptr<State> state_;
    explicit AsyncListener(std::shared_ptr<State> state) noexcept;

public:
    AsyncListener() noexcept = default;
    ~AsyncListener();
    AsyncListener(AsyncListener&&) noexcept;
    AsyncListener& operator=(AsyncListener&&) noexcept;
    AsyncListener(const AsyncListener&) = delete;
    AsyncListener& operator=(const AsyncListener&) = delete;

    [[nodiscard]] static Result<AsyncListener> listen(
        const Endpoint& endpoint, ListenOptions options = {});

    // A listener accepts at most one connection at a time. The returned future
    // owns the accepted Connection. The timeout includes executor queue time.
    [[nodiscard]] ::cx::Result<std::future<Result<Connection>>,
                               ::cx::async::ExecutorError>
    try_accept(::cx::async::Executor& executor,
               std::chrono::milliseconds timeout,
               std::stop_token stop = {});

    [[nodiscard]] bool open() const noexcept;
    void close() noexcept;
};

} // namespace cx::ipc
