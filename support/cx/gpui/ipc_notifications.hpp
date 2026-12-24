// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <stop_token>
#include <vector>
#include <cx/gpui/dispatcher.hpp>
#include <cx/gpui/state.hpp>
#include <cx/ipc/frame.hpp>

namespace cx::gpui {

// An owning model snapshot. Applications may decode the bytes in an owner-thread
// subscription, or supply a decoder that produces the next snapshot.
using NotificationPayload = std::vector<std::byte>;

enum class NotificationChannel { notifications, requests };
enum class NotificationResult {
    queued, ignored, too_large, dispatcher_rejected, stopped, disconnected, receive_error
};

// Opt-in bridge for a caller-provided local stream. No connection is opened.
// Construct on the dispatcher owner thread. Dispatcher and state must outlive
// the consumer and any concurrent calls into it. Stop and join the caller's
// receive loop before destroying the dispatcher or consumer.
class IpcNotifications {
    struct Control;
    std::shared_ptr<Control> control_;
public:
    using Decode = std::function<NotificationPayload(const NotificationPayload&)>;

    // An empty decoder stores the incoming bytes directly. A decoder runs on
    // the owner thread and can validate or transform a snapshot before set().
    IpcNotifications(Dispatcher&, State<NotificationPayload>&,
                     std::size_t max_payload,
                     NotificationChannel = NotificationChannel::notifications,
                     Decode = {});
    ~IpcNotifications();
    IpcNotifications(const IpcNotifications&) = delete;
    IpcNotifications& operator=(const IpcNotifications&) = delete;

    // Copies a bounded payload before posting. Safe from producer threads.
    // Queued work is skipped after stop(). Decoder and observer exceptions
    // propagate from Dispatcher::run_pending().
    NotificationResult submit(std::span<const std::byte> payload);

    // Call on the sole thread accessing this stream. A timeout or other
    // receive failure returns receive_error; clean EOF returns disconnected.
    // Neither closes the caller's stream. A stop token can interrupt receive.
    NotificationResult receive_one(cx::ipc::MessageStream&,
                                   std::chrono::milliseconds timeout,
                                   std::stop_token = {});

    // Idempotent. Prevents subsequent submissions and invalidates queued work.
    // An owner-thread callback already executing may finish.
    void stop() noexcept;
};

} // namespace cx::gpui
