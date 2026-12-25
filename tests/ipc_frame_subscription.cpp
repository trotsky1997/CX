// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/frame_subscription.hpp>

#include <cstdlib>
#include <array>
#include <utility>

namespace {

void require(bool condition) {
    if (!condition) std::abort();
}

cx::ipc::Frame notification(std::uint64_t id) {
    cx::ipc::Frame frame;
    frame.kind = cx::ipc::FrameKind::notification;
    frame.id = id;
    return frame;
}

void test_fanout_and_overflow() {
    using namespace cx::ipc;
    FrameSubscriptions publisher;
    auto slow = publisher.subscribe(1);
    auto fast = publisher.subscribe(3);
    auto zero = publisher.subscribe(0);
    auto first = publisher.publish(notification(41));
    require(first.sequence == 1 && first.delivered == 2 && first.overflowed == 1);
    auto second = publisher.publish(notification(42));
    require(second.sequence == 2 && second.delivered == 1 && second.overflowed == 2);
    require(slow.dropped() == 1 && zero.dropped() == 2);
    auto a = slow.try_receive();
    require(a.outcome == SubscriptionRead::message && a.message.has_value());
    require(a.message->sequence == 1 && a.message->frame.id == 41);
    require(slow.try_receive().outcome == SubscriptionRead::empty);
    auto b = fast.try_receive();
    auto c = fast.try_receive();
    require(b.message && b.message->sequence == 1 && b.message->frame.id == 41);
    require(c.message && c.message->sequence == 2 && c.message->frame.id == 42);
    require(zero.try_receive().outcome == SubscriptionRead::empty);
    Frame data;
    require(publisher.publish(data).sequence == 0);
    require(publisher.publish(notification(43)).sequence == 3);
    publisher.close();
    require(slow.closed() && fast.closed());
    require(slow.try_receive().message.has_value());
    require(slow.try_receive().outcome == SubscriptionRead::closed);
    require(fast.try_receive().message.has_value());
    require(fast.try_receive().outcome == SubscriptionRead::closed);
    require(publisher.publish(notification(44)).closed);
    require(publisher.subscribe(1).closed());
    publisher.close();
}

void test_unsubscribe_and_lifetime() {
    using namespace cx::ipc;
    FrameSubscription survivor;
    {
        FrameSubscriptions publisher;
        auto original = publisher.subscribe(2);
        auto detached = publisher.subscribe(2);
        require(publisher.publish(notification(7)).delivered == 2);
        detached.unsubscribe();
        require(detached.try_receive().outcome == SubscriptionRead::closed);
        survivor = std::move(original);
        require(original.closed());
        require(publisher.publish(notification(8)).delivered == 1);
    }
    require(survivor.closed());
    auto first = survivor.try_receive();
    auto second = survivor.try_receive();
    require(first.message && first.message->frame.id == 7);
    require(second.message && second.message->frame.id == 8);
    require(survivor.try_receive().outcome == SubscriptionRead::closed);
}

void test_payload_copy_isolates_subscribers() {
    using namespace cx::ipc;
    FrameSubscriptions publisher;
    auto first = publisher.subscribe(2);
    auto second = publisher.subscribe(2);
    const std::array<std::byte, 3> payload{std::byte{0}, std::byte{0xff}, std::byte{7}};
    Frame frame = notification(17);
    frame.format = PayloadFormat::bytes;
    frame.payload = cx::Buffer::copy(payload);
    auto published = publisher.publish(frame);
    require(published.sequence == 1 && published.delivered == 2);
    frame.payload.bytes()[1] = std::byte{1};
    frame.id = 99;
    auto a = first.try_receive();
    require(a.message && a.message->frame.id == 17);
    require(a.message->frame.payload.bytes()[1] == std::byte{0xff});
    a.message->frame.payload.bytes()[1] = std::byte{2};
    auto b = second.try_receive();
    require(b.message && b.message->frame.id == 17);
    require(b.message->frame.payload.bytes()[1] == std::byte{0xff});
    require(b.message->frame.payload.bytes()[0] == std::byte{0});
    Frame invalid;
    invalid.kind = FrameKind::response;
    invalid.payload = cx::Buffer::copy(payload);
    auto rejected = publisher.publish(invalid);
    require(rejected.sequence == 0 && rejected.delivered == 0);
    require(first.try_receive().outcome == SubscriptionRead::empty);
    require(second.try_receive().outcome == SubscriptionRead::empty);
    require(publisher.publish(notification(18)).sequence == 2);
}
void test_move_assignment_detaches_old_queue() {
    using namespace cx::ipc;
    FrameSubscriptions publisher;
    auto destination = publisher.subscribe(1);
    auto source = publisher.subscribe(1);
    destination = std::move(source);
    require(source.closed());
    auto delivery = publisher.publish(notification(9));
    require(delivery.delivered == 1 && delivery.overflowed == 0);
    require(destination.try_receive().message.has_value());
}

} // namespace

int main() {
    test_fanout_and_overflow();
    test_unsubscribe_and_lifetime();
    test_move_assignment_detaches_old_queue();
    test_payload_copy_isolates_subscribers();
}
