// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/ipc/message_queue.hpp"
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <string>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

using namespace cx::ipc;
using namespace std::chrono_literals;

namespace {
::cx::Bytes view(const std::array<std::byte, 1>& value) { return value; }

template<class T>
::cx::Bytes buffer_view(const T& buffer) {
    if constexpr (requires { buffer.bytes(); }) return buffer.bytes();
    else if constexpr (requires { buffer.view(); }) return buffer.view();
    else return {buffer.data(), buffer.size()};
}

void expect_byte(MessageQueue& queue, std::byte expected) {
    auto result = queue.receive(0ms);
    assert(result);
    auto bytes = buffer_view(*result);
    assert(bytes.size() == 1 && bytes[0] == expected);
}

template<class T>
void expect_error(const Result<T>& result, ErrorCode code) {
    assert(!result && result.error().code == code);
}
} // namespace

int main() {
#ifdef _WIN32
    const auto pid = _getpid();
#else
    const auto pid = getpid();
#endif
    const std::string name = "cx-queue-test-" + std::to_string(pid);
    constexpr auto producer = MessageQueueRole::producer;
    constexpr auto consumer = MessageQueueRole::consumer;
    constexpr std::size_t slots = 3;
    constexpr std::size_t maximum = 8;

    auto created = MessageQueue::create(name, producer, slots, maximum);
    assert(created);
    auto writer = std::move(*created);
    assert(writer.valid());
    // A separate thread avoids recursive native mutex acquisition.
    std::thread contention([&] {
        auto duplicate = MessageQueue::open(name, producer, slots, maximum);
        assert(!duplicate);
        assert(duplicate.error().code == ErrorCode::would_block);
    });
    contention.join();

    auto opened = MessageQueue::open(name, consumer, slots, maximum);
    assert(opened);
    auto reader = std::move(*opened);
    assert(reader.valid());
    auto mismatch = MessageQueue::open(name, consumer, slots + 1, maximum);
    assert(!mismatch);
    expect_error(reader.receive(0ms), ErrorCode::timeout);
    expect_error(writer.receive(0ms), ErrorCode::permission);
    const std::array<std::byte, 1> a{std::byte{1}}, b{std::byte{2}}, c{std::byte{3}}, d{std::byte{4}};
    expect_error(reader.send(view(a), 0ms), ErrorCode::permission);
    std::array<std::byte, maximum + 1> oversized{};
    expect_error(writer.send(oversized, 0ms), ErrorCode::limit);
    auto sent_a = writer.send(view(a), 0ms);
    auto sent_b = writer.send(view(b), 0ms);
    auto sent_c = writer.send(view(c), 0ms);
    assert(sent_a && sent_b && sent_c);
    expect_error(writer.send(view(d), 0ms), ErrorCode::timeout);
    expect_byte(reader, a[0]);
    auto sent_d = writer.send(view(d), 0ms);
    assert(sent_d);
    expect_byte(reader, b[0]);
    expect_byte(reader, c[0]);
    expect_byte(reader, d[0]);
    expect_error(reader.receive(0ms), ErrorCode::timeout);

    std::stop_source cancelled;
    cancelled.request_stop();
    expect_error(writer.send(view(a), 0ms, cancelled.get_token()), ErrorCode::interrupted);
    auto empty_sent = writer.send({}, 0ms);
    assert(empty_sent);
    expect_error(reader.receive(0ms, cancelled.get_token()), ErrorCode::interrupted);
    auto empty = reader.receive(0ms);
    assert(empty && buffer_view(*empty).empty());
    expect_error(reader.receive(0ms), ErrorCode::timeout);
    expect_error(writer.send(view(a), -1ms), ErrorCode::limit);
    expect_error(reader.receive(-1ms), ErrorCode::limit);

    // Exercise wraparound and the native wait path with independent instances.
    reader.close();
    std::thread consumer_thread([&] {
        auto endpoint = MessageQueue::open(name, consumer, slots, maximum);
        assert(endpoint);
        for (unsigned i = 0; i < 30; ++i) {
            auto message = endpoint->receive(5s);
            assert(message);
            auto bytes = buffer_view(*message);
            assert(bytes.size() == 1 && bytes[0] == static_cast<std::byte>(i));
        }
        endpoint->close();
    });
    for (unsigned i = 0; i < 30; ++i) {
        const std::array<std::byte, 1> value{static_cast<std::byte>(i)};
        auto sent = writer.send(value, 5s);
        assert(sent);
    }
    consumer_thread.join();
    writer.close();
    assert(!writer.valid());
    expect_error(writer.send(view(a), 0ms), ErrorCode::closed);
    auto after_close = MessageQueue::open(name, consumer, slots, maximum);
    assert(!after_close);
    auto recreated = MessageQueue::create(name, consumer, slots, maximum);
    assert(recreated);
    recreated->close();
}
