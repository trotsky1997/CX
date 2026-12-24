// SPDX-License-Identifier: Apache-2.0
#include "frame_subscription.hpp"

#include <limits>
#include <new>
#include <utility>

namespace cx::ipc {

FrameSubscription::FrameSubscription(std::shared_ptr<Queue> queue) noexcept
    : queue_(std::move(queue)) {}

FrameSubscription::~FrameSubscription() { unsubscribe(); }

FrameSubscription::FrameSubscription(FrameSubscription&& other) noexcept = default;

FrameSubscription& FrameSubscription::operator=(FrameSubscription&& other) noexcept {
    if (this != &other) {
        unsubscribe();
        queue_ = std::move(other.queue_);
    }
    return *this;
}

SubscriptionResult FrameSubscription::try_receive() {
    if (!queue_) return {SubscriptionRead::closed, std::nullopt};
    if (!queue_->messages.empty()) {
        auto message = std::move(queue_->messages.front());
        queue_->messages.pop_front();
        return {SubscriptionRead::message, std::move(message)};
    }
    return {queue_->closed ? SubscriptionRead::closed : SubscriptionRead::empty,
            std::nullopt};
}

std::uint64_t FrameSubscription::dropped() const noexcept {
    return queue_ ? queue_->dropped : 0;
}

std::size_t FrameSubscription::pending() const noexcept {
    return queue_ ? queue_->messages.size() : 0;
}

bool FrameSubscription::closed() const noexcept { return !queue_ || queue_->closed; }

void FrameSubscription::unsubscribe() noexcept {
    if (queue_) {
        queue_->closed = true;
        queue_->messages.clear();
        queue_.reset();
    }
}

FrameSubscriptions::~FrameSubscriptions() { close(); }

FrameSubscription FrameSubscriptions::subscribe(std::size_t capacity) {
    auto queue = std::make_shared<FrameSubscription::Queue>(capacity);
    queue->closed = closed_;
    if (!closed_) queues_.push_back(queue);
    return FrameSubscription(std::move(queue));
}

SubscriptionDelivery FrameSubscriptions::publish(const Frame& notification) {
    if (closed_) return {0, 0, 0, true};
    if (notification.kind != FrameKind::notification) return {};
    if (sequence_ == std::numeric_limits<std::uint64_t>::max()) {
        close();
        return {0, 0, 0, true};
    }
    SubscriptionDelivery result{++sequence_, 0, 0, false};
    auto it = queues_.begin();
    while (it != queues_.end()) {
        auto queue = it->lock();
        if (!queue || queue->closed) {
            it = queues_.erase(it);
            continue;
        }
        if (queue->messages.size() >= queue->capacity) {
            if (queue->dropped != std::numeric_limits<std::uint64_t>::max())
                ++queue->dropped;
            ++result.overflowed;
        } else {
            try {
                queue->messages.push_back(SubscriptionMessage{result.sequence, notification.clone()});
                ++result.delivered;
            } catch(const std::bad_alloc&) {
                if(queue->dropped!=std::numeric_limits<std::uint64_t>::max()) ++queue->dropped;
                ++result.overflowed;
            }
        }
        ++it;
    }
    return result;
}

void FrameSubscriptions::close() noexcept {
    if (closed_) return;
    closed_ = true;
    for (auto& weak : queues_) {
        if (auto queue = weak.lock()) queue->closed = true;
    }
    queues_.clear();
}

SubscribedMultiplexer::SubscribedMultiplexer(Connection connection, RequestLimits request_limits,
                                             FrameLimits frame_limits)
    : mux_(std::move(connection), request_limits, frame_limits) {}

SubscribedMultiplexer::SubscribedMultiplexer(MessageStream stream, RequestLimits request_limits)
    : mux_(std::move(stream), request_limits) {}

SubscribedMultiplexer::~SubscribedMultiplexer() { close(); }

FrameSubscription SubscribedMultiplexer::subscribe(std::size_t capacity) {
    if (!mux_.open()) subscriptions_.close();
    return subscriptions_.subscribe(capacity);
}

Result<std::uint64_t> SubscribedMultiplexer::submit(PayloadFormat format, ::cx::Buffer payload,
                                                  std::chrono::milliseconds timeout,
                                                  std::stop_token stop) {
    auto result = mux_.submit(format, std::move(payload), timeout, stop);
    if (!mux_.open()) subscriptions_.close();
    return result;
}

Result<void> SubscribedMultiplexer::cancel(std::uint64_t id, std::chrono::milliseconds timeout,
                                           std::stop_token stop) {
    auto result = mux_.cancel(id, timeout, stop);
    if (!mux_.open()) subscriptions_.close();
    return result;
}

Result<std::optional<RequestMultiplexer::Event>> SubscribedMultiplexer::pump(
    std::chrono::milliseconds timeout, std::stop_token stop) {
    auto result = mux_.pump(timeout, stop);
    if (!mux_.open()) subscriptions_.close();
    if (result && result.value()) {
        auto& event = *result.value();
        if (event.kind == RequestMultiplexer::Event::Kind::notification && event.notification) {
            (void)subscriptions_.publish(*event.notification);
            event.notification.reset();
        }
    }
    return result;
}

void SubscribedMultiplexer::close() noexcept {
    mux_.close();
    subscriptions_.close();
}

} // namespace cx::ipc
