// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/async/cancel.hpp"
#include "../support/cx/async/channel.hpp"

#include <atomic>
#include <cassert>
#include <thread>

int main() {
    using namespace cx::async;

    // Copies of a source and its tokens share cancellation state.
    StopSource source;
    StopSource source_copy = source;
    StopToken token = source.token();
    StopToken token_copy = token;

    assert(token.stop_possible());
    assert(!token.stop_requested());
    assert(!token.reason().has_value());
    assert(source_copy.request_stop(StopReason::parent));
    assert(token.stop_requested());
    assert(token_copy.stop_requested());
    assert(token.reason() == StopReason::parent);
    assert(token.native_token().stop_requested());

    // The first request wins; later requests do not replace its reason.
    assert(!source.request_stop(StopReason::timeout));
    assert(!source_copy.request_stop(StopReason::requested));
    assert(token.reason() == StopReason::parent);

    StopToken empty_token;
    assert(!empty_token.stop_possible());
    assert(!empty_token.stop_requested());
    assert(!empty_token.reason().has_value());
    assert(!empty_token.native_token().stop_possible());

    // A pre-cancelled token prevents a bounded-channel send from enqueueing.
    auto pre_cancelled_channel = make_channel<int>(1);
    assert(pre_cancelled_channel.has_value());
    auto pre_cancelled_endpoints = std::move(*pre_cancelled_channel);
    StopSource pre_cancel_source;
    assert(pre_cancel_source.request_stop());
    int pre_cancel_value = 17;
    auto pre_cancel_send = pre_cancelled_endpoints.sender.send(
        pre_cancel_value, pre_cancel_source.token().native_token());
    assert(!pre_cancel_send);
    assert(pre_cancel_send.error() == ChannelError::cancelled);
    auto pre_cancel_receive = pre_cancelled_endpoints.receiver.try_receive();
    assert(!pre_cancel_receive);
    assert(pre_cancel_receive.error() == ChannelError::empty);

    // A blocked send completes when the receiver side closes.
    auto close_channel = make_channel<int>(1);
    assert(close_channel.has_value());
    auto close_endpoints = std::move(*close_channel);
    int first = 1;
    assert(close_endpoints.sender.try_send(first));

    std::atomic<bool> close_send_started{false};
    bool close_send_ok = true;
    ChannelError close_send_error = ChannelError::empty;
    int second = 2;
    std::thread close_sender([&] {
        close_send_started.store(true, std::memory_order_release);
        auto result = close_endpoints.sender.send(second);
        close_send_ok = result.has_value();
        if (!result) close_send_error = result.error();
    });
    while (!close_send_started.load(std::memory_order_acquire)) std::this_thread::yield();
    close_endpoints.receiver.close();
    close_sender.join();
    assert(!close_send_ok);
    assert(close_send_error == ChannelError::closed);

    // A blocked send returns cancelled when its stop token is requested.
    auto cancel_channel = make_channel<int>(1);
    assert(cancel_channel.has_value());
    auto cancel_endpoints = std::move(*cancel_channel);
    int queued = 3;
    assert(cancel_endpoints.sender.try_send(queued));

    StopSource channel_stop_source;
    std::atomic<bool> cancel_send_started{false};
    bool cancel_send_ok = true;
    ChannelError cancel_send_error = ChannelError::empty;
    int waiting = 4;
    std::thread cancel_sender([&] {
        cancel_send_started.store(true, std::memory_order_release);
        auto result = cancel_endpoints.sender.send(
            waiting, channel_stop_source.token().native_token());
        cancel_send_ok = result.has_value();
        if (!result) cancel_send_error = result.error();
    });
    while (!cancel_send_started.load(std::memory_order_acquire)) std::this_thread::yield();
    assert(channel_stop_source.request_stop());
    cancel_sender.join();
    assert(!cancel_send_ok);
    assert(cancel_send_error == ChannelError::cancelled);
    auto queued_result = cancel_endpoints.receiver.try_receive();
    assert(queued_result.has_value());
    assert(queued_result->has_value());
    assert(**queued_result == 3);
}
