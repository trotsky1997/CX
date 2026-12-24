// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/ipc/frame.hpp>
#include <cx/async/executor.hpp>
#include <chrono>
#include <future>
#include <memory>
#include <stop_token>

namespace cx::ipc {

using MessageFuture = std::future<Result<void>>;
using ReceiveFuture = std::future<Result<std::optional<Frame>>>;
using MessageSubmitResult = ::cx::Result<MessageFuture, ::cx::async::ExecutorError>;
using ReceiveSubmitResult = ::cx::Result<ReceiveFuture, ::cx::async::ExecutorError>;

// Owns one local MessageStream. Calls are serialized because Connection and
// MessageStream are confined to one owning thread. While an operation is
// pending, close() and stop requests are observed within a short polling interval.
class AsyncMessageStream {
    struct State;
    std::shared_ptr<State> state_;
    explicit AsyncMessageStream(std::shared_ptr<State> state) noexcept;

public:
    AsyncMessageStream() noexcept = default;
    explicit AsyncMessageStream(Connection connection, FrameLimits limits = {});
    ~AsyncMessageStream();
    AsyncMessageStream(AsyncMessageStream&&) noexcept;
    AsyncMessageStream& operator=(AsyncMessageStream&&) noexcept;
    AsyncMessageStream(const AsyncMessageStream&) = delete;
    AsyncMessageStream& operator=(const AsyncMessageStream&) = delete;

    // The deadline starts at submission and includes executor queue time.
    // Payload limits are enforced by MessageStream's FrameLimits.
    [[nodiscard]] MessageSubmitResult try_send(
        ::cx::async::Executor& executor, Frame frame,
        std::chrono::milliseconds timeout, std::stop_token stop = {});
    [[nodiscard]] ReceiveSubmitResult try_receive(
        ::cx::async::Executor& executor,
        std::chrono::milliseconds timeout, std::stop_token stop = {});

    [[nodiscard]] bool open() const noexcept;
    void close() noexcept;
};

} // namespace cx::ipc
