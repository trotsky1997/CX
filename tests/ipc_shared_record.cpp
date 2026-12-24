// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/ipc/shared_record.hpp"
#include "../support/cx/ipc/named_mutex.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <future>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace {
using namespace cx::ipc;
using namespace std::chrono_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class T>
T take(Result<T> result) {
    if (!result) throw std::runtime_error("Unexpected operation failure");
    return std::move(result.value());
}

void require_success(Result<void> result) {
    require(result.has_value(), "Expected success");
}

template<class T>
void require_error(const Result<T>& result, ErrorCode code) {
    require(!result && result.error().code == code, "Unexpected error result");
}

void check_payload(const SharedRecordSnapshot& snapshot, std::uint64_t generation,
                   ::cx::Bytes expected) {
    require(snapshot.generation == generation, "Unexpected generation");
    const auto actual = snapshot.payload.bytes();
    require(actual.size() == expected.size(), "Unexpected payload size");
    require(std::equal(actual.begin(), actual.end(), expected.begin()), "Unexpected payload bytes");
}

void exercise_record() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::string name = "cx_shared_record_test_" + std::to_string(stamp);
    constexpr std::size_t capacity = 64;
    auto creator = take(SharedRecord::create(name, capacity));
    auto peer = take(SharedRecord::open(name, capacity));
    require(creator.valid() && peer.valid(), "Record should be valid");
    require(creator.capacity() == capacity && peer.capacity() == capacity, "Capacity mismatch");
    require(!take(peer.read(1s)).has_value(), "Initial record should have no value");
    require(!SharedRecord::create(name, capacity), "Duplicate creation should fail");
    require(!SharedRecord::open(name, capacity + 1), "Mismatched capacity should fail");

    require_success(creator.publish({}, 1s));
    auto empty = take(peer.read(1s));
    require(empty.has_value(), "Empty publish should create a value");
    check_payload(*empty, 1, {});

    std::array<std::byte, capacity> payload{};
    for (std::size_t i = 0; i < payload.size(); ++i)
        payload[i] = static_cast<std::byte>(i);
    require_success(peer.publish(payload, 1s));
    auto saved = take(creator.read(1s));
    require(saved.has_value(), "Published value missing");
    check_payload(*saved, 2, payload);

    const std::array<std::byte, 2> replacement{std::byte{0xff}, std::byte{0}};
    require_success(creator.publish(replacement, 1s));
    auto latest = take(peer.read(1s));
    require(latest.has_value(), "Latest value missing");
    check_payload(*latest, 3, replacement);
    check_payload(*saved, 2, payload);

    std::array<std::byte, capacity + 1> oversized{};
    require_error(peer.publish(oversized, 1s), ErrorCode::limit);
    require_error(peer.read(-1ms), ErrorCode::limit);
    std::stop_source stopped;
    stopped.request_stop();
    require_error(peer.read(1s, stopped.get_token()), ErrorCode::interrupted);
    require_error(peer.publish({}, 1s, stopped.get_token()), ErrorCode::interrupted);

    // Hold the same named mutex on another thread to exercise bounded waits.
    std::promise<bool> acquired_signal;
    auto acquired_future = acquired_signal.get_future();
    std::promise<void> release_signal;
    auto release_future = release_signal.get_future();
    std::jthread holder([&] {
        auto opened = NamedMutex::open(name + ".record.mutex");
        if (!opened) {
            acquired_signal.set_value(false);
            return;
        }
        auto acquired = opened.value().lock_for(1s);
        if (!acquired || acquired.value() == MutexAcquire::timeout) {
            acquired_signal.set_value(false);
            return;
        }
        acquired_signal.set_value(true);
        release_future.wait();
        (void)opened.value().unlock();
    });
    const bool locked = acquired_future.get();
    if (!locked) {
        release_signal.set_value();
        holder.join();
        throw std::runtime_error("Could not acquire test mutex");
    }
    auto timed_read = peer.read(20ms);
    auto timed_publish = creator.publish({}, 20ms);
    release_signal.set_value();
    holder.join();
    require_error(timed_read, ErrorCode::timeout);
    require_error(timed_publish, ErrorCode::timeout);
    auto unchanged = take(peer.read(1s));
    require(unchanged.has_value(), "Value should remain present");
    check_payload(*unchanged, 3, replacement);

    peer.close();
    require(!peer.valid(), "Closed record should be invalid");
    require_error(peer.read(1s), ErrorCode::closed);
    require_error(peer.publish({}, 1s), ErrorCode::closed);
    auto reopened = take(SharedRecord::open(name, capacity));
    auto retained = take(reopened.read(1s));
    require(retained.has_value(), "Reopened value missing");
    check_payload(*retained, 3, replacement);
    auto moved = std::move(reopened);
    require(moved.valid() && !reopened.valid(), "Move should transfer ownership");
}

} // namespace

int main() {
    exercise_record();
    return 0;
}
