// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/core/buffer.hpp>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

namespace cx::model::capnp::rpc {

enum class SendStatus { sent, full, peer_closed, closed };
enum class ReceiveStatus { received, empty, peer_closed, closed };

// A full or closed send returns the original Buffer in `rejected`.
struct SendResult {
    SendStatus status;
    std::optional<::cx::Buffer> rejected;
};

struct ReceiveResult {
    ReceiveStatus status;
    std::optional<::cx::Buffer> message;
};

namespace detail {
struct LocalChannel {
    explicit LocalChannel(std::size_t messages, std::size_t bytes)
        : max_messages(messages), max_bytes(bytes) {}
    std::mutex mutex;
    std::deque<::cx::Buffer> queue;
    const std::size_t max_messages;
    const std::size_t max_bytes;
    std::size_t queued_bytes = 0;
    bool sender_closed = false;
    bool receiver_closed = false;
};
} // namespace detail

class LocalEndpoint {
    std::shared_ptr<detail::LocalChannel> outgoing_;
    std::shared_ptr<detail::LocalChannel> incoming_;
    bool closed_ = false;

    LocalEndpoint(std::shared_ptr<detail::LocalChannel> outgoing,
                  std::shared_ptr<detail::LocalChannel> incoming)
        : outgoing_(std::move(outgoing)), incoming_(std::move(incoming)) {}
    friend std::pair<LocalEndpoint, LocalEndpoint>
    make_local_pair(std::size_t, std::size_t);

  public:
    LocalEndpoint(const LocalEndpoint&) = delete;
    LocalEndpoint& operator=(const LocalEndpoint&) = delete;
    LocalEndpoint(LocalEndpoint&& other) noexcept
        : outgoing_(std::move(other.outgoing_)), incoming_(std::move(other.incoming_)),
          closed_(std::exchange(other.closed_, true)) {}
    LocalEndpoint& operator=(LocalEndpoint&& other) noexcept {
        if (this != &other) {
            close();
            outgoing_ = std::move(other.outgoing_);
            incoming_ = std::move(other.incoming_);
            closed_ = std::exchange(other.closed_, true);
        }
        return *this;
    }
    ~LocalEndpoint() { close(); }

    [[nodiscard]] SendResult try_send(::cx::Buffer message) {
        if (closed_ || !outgoing_)
            return {SendStatus::closed, std::optional<::cx::Buffer>(std::move(message))};
        std::lock_guard lock(outgoing_->mutex);
        if (outgoing_->receiver_closed)
            return {SendStatus::peer_closed, std::optional<::cx::Buffer>(std::move(message))};
        if (outgoing_->sender_closed)
            return {SendStatus::closed, std::optional<::cx::Buffer>(std::move(message))};
        const auto size = message.size();
        if (outgoing_->queue.size() >= outgoing_->max_messages ||
            size > outgoing_->max_bytes - outgoing_->queued_bytes)
            return {SendStatus::full, std::optional<::cx::Buffer>(std::move(message))};
        outgoing_->queued_bytes += size;
        outgoing_->queue.push_back(std::move(message));
        return {SendStatus::sent, std::nullopt};
    }

    [[nodiscard]] ReceiveResult try_receive() {
        if (!incoming_) return {ReceiveStatus::closed, std::nullopt};
        std::lock_guard lock(incoming_->mutex);
        if (!incoming_->queue.empty()) {
            const auto size = incoming_->queue.front().size();
            ::cx::Buffer message = std::move(incoming_->queue.front());
            incoming_->queue.pop_front();
            incoming_->queued_bytes -= size;
            return {ReceiveStatus::received, std::optional<::cx::Buffer>(std::move(message))};
        }
        if (closed_) return {ReceiveStatus::closed, std::nullopt};
        if (incoming_->sender_closed) return {ReceiveStatus::peer_closed, std::nullopt};
        return {ReceiveStatus::empty, std::nullopt};
    }

    // Stops local sends and tells the peer its receive stream will end after drain.
    // Also rejects future sends from the peer; already queued messages remain readable.
    void close() noexcept {
        if (closed_) return;
        closed_ = true;
        if (outgoing_) {
            std::lock_guard lock(outgoing_->mutex);
            outgoing_->sender_closed = true;
        }
        if (incoming_) {
            std::lock_guard lock(incoming_->mutex);
            incoming_->receiver_closed = true;
        }
    }
};

inline std::pair<LocalEndpoint, LocalEndpoint>
make_local_pair(std::size_t max_messages, std::size_t max_bytes) {
    auto a_to_b = std::make_shared<detail::LocalChannel>(max_messages, max_bytes);
    auto b_to_a = std::make_shared<detail::LocalChannel>(max_messages, max_bytes);
    return {LocalEndpoint(a_to_b, b_to_a), LocalEndpoint(b_to_a, a_to_b)};
}

} // namespace cx::model::capnp::rpc
