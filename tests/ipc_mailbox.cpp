// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/ipc/mailbox.hpp"
#include <array>
#include <chrono>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string unique_name() {
    std::random_device random;
    return "cxmail-" + std::to_string(random()) + "-" + std::to_string(random()) + "-" +
           std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
}
}

int main() {
    using namespace cx::ipc;
    using namespace std::chrono_literals;
    const auto name = unique_name();
    auto created = Mailbox::create(name, MailboxRole::producer, 64);
    require(bool(created), "create");
    auto producer = std::move(created.value());
    auto opened = Mailbox::open(name, MailboxRole::consumer, 64);
    require(bool(opened), "open");
    auto consumer = std::move(opened.value());
    require(producer.capacity() == 64 && consumer.capacity() == 64, "capacity");
    require(!Mailbox::create(name, MailboxRole::producer, 64), "exclusive creation");

    const std::array<std::byte, 3> data{std::byte{0}, std::byte{0xff}, std::byte{42}};
    auto wrong_role = consumer.send(data, 0ms);
    require(!wrong_role && wrong_role.error().code == ErrorCode::permission, "role");
    auto empty_slot = consumer.receive(0ms);
    require(!empty_slot && empty_slot.error().code == ErrorCode::timeout, "empty timeout");
    auto sent = producer.send(data, 1000ms);
    require(bool(sent), "send");
    auto full = producer.send(data, 0ms);
    require(!full && full.error().code == ErrorCode::timeout, "full timeout");
    auto received = consumer.receive(1000ms);
    require(bool(received), "receive");
    require(received.value().size() == data.size(), "length");
    for (std::size_t i = 0; i < data.size(); ++i)
        require(received.value().bytes()[i] == data[i], "payload");

    std::array<std::byte, 65> oversized{};
    auto rejected = producer.send(oversized, 0ms);
    require(!rejected && rejected.error().code == ErrorCode::limit, "capacity limit");
    require(bool(producer.send({}, 0ms)), "empty send");
    auto empty = consumer.receive(0ms);
    require(bool(empty) && empty.value().empty(), "empty message");
    require(received.value().bytes()[1] == std::byte{0xff}, "copy ownership");

    std::stop_source stop;
    stop.request_stop();
    auto cancelled = consumer.receive(1000ms, stop.get_token());
    require(!cancelled && cancelled.error().code == ErrorCode::interrupted, "cancellation");

    // Each mailbox instance is used by only one thread at a time.
    std::jthread writer([&] {
        for (unsigned i = 0; i < 32; ++i) {
            const std::array<std::byte, 1> value{static_cast<std::byte>(i)};
            if (!producer.send(value, 5000ms)) return;
        }
    });
    for (unsigned i = 0; i < 32; ++i) {
        auto item = consumer.receive(5000ms);
        require(bool(item) && item.value().size() == 1, "stream receive");
        require(item.value().bytes()[0] == static_cast<std::byte>(i), "ordering");
    }
    writer.join();
    consumer.close();
    auto closed = consumer.receive(0ms);
    require(!closed && closed.error().code == ErrorCode::closed, "closed");
    producer.close();
}
