// SPDX-License-Identifier: Apache-2.0
#include <cx/gpui/ipc_notifications.hpp>

#include <array>
#include <cassert>
#include <thread>
#include <stdexcept>

// Explicit in-process delivery fixture for the same bounded submission path
// used after MessageStream frame filtering. No transport setup is required.
int main() {
    using namespace cx::gpui;
    using R = NotificationResult;
    Dispatcher dispatcher(2);
    State<NotificationPayload> model({});
    const auto owner = std::this_thread::get_id();
    unsigned notifications = 0;
    auto subscription = model.subscribe([&](const NotificationPayload& value) {
        assert(std::this_thread::get_id() == owner);
        assert(value.size() == 2);
        ++notifications;
    });
    IpcNotifications consumer(dispatcher, model, 2);
    std::array<std::byte, 2> bytes{std::byte{1}, std::byte{2}};
    R result = R::stopped;
    std::thread producer([&] { result = consumer.submit(bytes); });
    producer.join();
    assert(result == R::queued);
    bytes[0] = std::byte{9};
    assert(model.get().empty());
    assert(dispatcher.run_pending(1) == 1);
    assert(model.get()[0] == std::byte{1});
    assert(notifications == 1);

    std::array<std::byte, 3> oversized{};
    result = consumer.submit(oversized);
    assert(result == R::too_large);
    result = consumer.submit(bytes);
    assert(result == R::queued);
    result = consumer.submit(bytes);
    assert(result == R::queued);
    result = consumer.submit(bytes);
    assert(result == R::dispatcher_rejected);
    consumer.stop();
    assert(dispatcher.run_pending(2) == 2);
    assert(notifications == 1);
    result = consumer.submit(bytes);
    assert(result == R::stopped);

    {
        IpcNotifications temporary(dispatcher, model, 2, NotificationChannel::requests,
            [](const NotificationPayload& input) {
                auto output = input;
                output[0] = std::byte{7};
                return output;
            });
        result = temporary.submit(bytes);
        assert(result == R::queued);
        assert(dispatcher.run_pending(1) == 1);
        assert(model.get()[0] == std::byte{7});
        result = temporary.submit(bytes);
        assert(result == R::queued);
    }
    assert(dispatcher.run_pending(1) == 1);
    assert(notifications == 2);
    {
        const auto before=model.get();
        IpcNotifications expanding(dispatcher,model,2,NotificationChannel::notifications,
            [](const NotificationPayload&) { return NotificationPayload(3); });
        assert(expanding.submit(bytes)==R::queued);
        bool bounded=false;
        try { (void)dispatcher.run_pending(1); } catch(const std::length_error&) { bounded=true; }
        assert(bounded && model.get()==before && notifications==2);
    }
    return 0;
}
