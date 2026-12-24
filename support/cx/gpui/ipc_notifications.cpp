// SPDX-License-Identifier: Apache-2.0
#include <cx/gpui/ipc_notifications.hpp>

#include <atomic>
#include <stdexcept>
#include <utility>

namespace cx::gpui {

struct IpcNotifications::Control {
    Dispatcher& dispatcher;
    State<NotificationPayload>& state;
    const std::size_t max_payload;
    const NotificationChannel channel;
    Decode decode;
    std::atomic<bool> stopped{false};

    Control(Dispatcher& d, State<NotificationPayload>& s, std::size_t max,
            NotificationChannel c, Decode fn)
        : dispatcher(d), state(s), max_payload(max), channel(c), decode(std::move(fn)) {}
};

IpcNotifications::IpcNotifications(Dispatcher& dispatcher,
                                   State<NotificationPayload>& state,
                                   std::size_t max_payload,
                                   NotificationChannel channel, Decode decode) {
    if (!dispatcher.is_owner())
        throw std::logic_error("IpcNotifications must be constructed on the owner thread");
    if (max_payload == 0)
        throw std::invalid_argument("max_payload must be positive");
    control_ = std::make_shared<Control>(dispatcher, state, max_payload, channel,
                                         std::move(decode));
}

IpcNotifications::~IpcNotifications() { stop(); }

void IpcNotifications::stop() noexcept {
    control_->stopped.store(true, std::memory_order_release);
}

NotificationResult IpcNotifications::submit(std::span<const std::byte> payload) {
    auto c = control_;
    if (c->stopped.load(std::memory_order_acquire)) return NotificationResult::stopped;
    if (payload.size() > c->max_payload) return NotificationResult::too_large;
    NotificationPayload owned(payload.begin(), payload.end());
    std::weak_ptr<Control> weak = c;
    if (!c->dispatcher.post([weak, owned = std::move(owned)]() mutable {
            auto current = weak.lock();
            if (!current || current->stopped.load(std::memory_order_acquire)) return;
            auto next = current->decode ? current->decode(owned) : std::move(owned);
            if(next.size()>current->max_payload) throw std::length_error("Decoded notification exceeds the retained payload budget");
            if (!current->stopped.load(std::memory_order_acquire))
                current->state.set(std::move(next));
        })) return NotificationResult::dispatcher_rejected;
    return NotificationResult::queued;
}

NotificationResult IpcNotifications::receive_one(cx::ipc::MessageStream& stream,
                                                std::chrono::milliseconds timeout,
                                                std::stop_token stop_token) {
    if (control_->stopped.load(std::memory_order_acquire) || stop_token.stop_requested())
        return NotificationResult::stopped;
    auto received = stream.receive_for(timeout, stop_token);
    if (control_->stopped.load(std::memory_order_acquire) || stop_token.stop_requested())
        return NotificationResult::stopped;
    if (!received) return NotificationResult::receive_error;
    auto frame = std::move(received.value());
    if (!frame) return NotificationResult::disconnected;
    const auto expected = control_->channel == NotificationChannel::notifications
        ? cx::ipc::FrameKind::notification : cx::ipc::FrameKind::request;
    if (frame->kind != expected) return NotificationResult::ignored;
    return submit(frame->payload.bytes());
}

} // namespace cx::gpui
