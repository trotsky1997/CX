// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "request_multiplexer.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <stop_token>
#include <vector>

namespace cx::ipc {

struct SubscriptionMessage {
    std::uint64_t sequence;
    Frame frame;
};

enum class SubscriptionRead { message, empty, closed };

struct SubscriptionResult {
    SubscriptionRead outcome;
    std::optional<SubscriptionMessage> message;
};

// All operations, including destruction, are confined to the owning thread.
// A subscription remains readable after its publisher closes, until drained.
class FrameSubscription {
    struct Queue {
        explicit Queue(std::size_t limit) : capacity(limit) {}
        std::size_t capacity;
        std::deque<SubscriptionMessage> messages;
        std::uint64_t dropped = 0;
        bool closed = false;
    };
    std::shared_ptr<Queue> queue_;
    explicit FrameSubscription(std::shared_ptr<Queue> queue) noexcept;
    friend class FrameSubscriptions;

public:
    FrameSubscription() noexcept = default;
    ~FrameSubscription();
    FrameSubscription(FrameSubscription&&) noexcept;
    FrameSubscription& operator=(FrameSubscription&&) noexcept;
    FrameSubscription(const FrameSubscription&) = delete;
    FrameSubscription& operator=(const FrameSubscription&) = delete;

    [[nodiscard]] SubscriptionResult try_receive();
    [[nodiscard]] std::uint64_t dropped() const noexcept;
    [[nodiscard]] std::size_t pending() const noexcept;
    [[nodiscard]] bool closed() const noexcept;
    // Discards queued messages and detaches this handle from its publisher.
    void unsubscribe() noexcept;
};

struct SubscriptionDelivery {
    std::uint64_t sequence = 0;
    std::size_t delivered = 0;
    std::size_t overflowed = 0;
    bool closed = false;
};

// Owns the notification fan-out. Each subscriber has an independent bounded
// queue. When full, the newest notification is dropped for that subscriber.
class FrameSubscriptions {
    std::vector<std::weak_ptr<FrameSubscription::Queue>> queues_;
    std::uint64_t sequence_ = 0;
    bool closed_ = false;

public:
    FrameSubscriptions() = default;
    ~FrameSubscriptions();
    FrameSubscriptions(const FrameSubscriptions&) = delete;
    FrameSubscriptions& operator=(const FrameSubscriptions&) = delete;
    FrameSubscriptions(FrameSubscriptions&&) = delete;
    FrameSubscriptions& operator=(FrameSubscriptions&&) = delete;

    // Zero capacity is valid and reports overflow for every notification.
    // Subscribing after close returns an already closed handle.
    [[nodiscard]] FrameSubscription subscribe(std::size_t capacity);
    // Only notification frames are published. Other kinds leave the sequence
    // unchanged and return a zero sequence. Sequence exhaustion closes the hub.
    [[nodiscard]] SubscriptionDelivery publish(const Frame& notification);
    void close() noexcept;
    [[nodiscard]] bool closed() const noexcept { return closed_; }
};

// Owns the multiplexer and its notification fan-out. Pumping remains explicit.
// Reply IDs and payloads retain the multiplexer semantics. A notification is
// delivered to subscribers and its payload is consumed from the returned event.
class SubscribedMultiplexer {
    RequestMultiplexer mux_;
    FrameSubscriptions subscriptions_;

public:
    explicit SubscribedMultiplexer(Connection connection, RequestLimits request_limits = {},
                                   FrameLimits frame_limits = {});
    explicit SubscribedMultiplexer(MessageStream stream, RequestLimits request_limits = {});
    ~SubscribedMultiplexer();
    SubscribedMultiplexer(const SubscribedMultiplexer&) = delete;
    SubscribedMultiplexer& operator=(const SubscribedMultiplexer&) = delete;

    [[nodiscard]] FrameSubscription subscribe(std::size_t capacity);
    [[nodiscard]] Result<std::uint64_t> submit(PayloadFormat format, ::cx::Buffer payload,
                                               std::chrono::milliseconds timeout,
                                               std::stop_token stop = {});
    [[nodiscard]] Result<void> cancel(std::uint64_t id, std::chrono::milliseconds timeout,
                                      std::stop_token stop = {});
    [[nodiscard]] Result<std::optional<RequestMultiplexer::Event>> pump(
        std::chrono::milliseconds timeout, std::stop_token stop = {});
    [[nodiscard]] std::optional<Frame> take(std::uint64_t id) { return mux_.take(id); }
    [[nodiscard]] bool open() const noexcept { return mux_.open(); }
    void close() noexcept;
};

} // namespace cx::ipc
