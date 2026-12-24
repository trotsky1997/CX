// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/named_mutex.hpp>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <random>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>

namespace {
using namespace cx::ipc;
using namespace std::chrono_literals;

void require(bool condition) { if (!condition) std::abort(); }

std::string local_name() {
    std::random_device random;
    return "test." + std::to_string(random()) + "." + std::to_string(random());
}

void test_contention_cancel_release_move() {
    auto created = NamedMutex::create(local_name());
    require(created.has_value());
    NamedMutex owner = std::move(*created);
    require(owner.valid() && !created->valid());
    auto opened = NamedMutex::open(local_name());
    // Use the actual creator's logical name in this contention case.
    owner.close();
    (void)opened;

    auto name = local_name();
    auto first = NamedMutex::create(name);
    require(first.has_value());
    NamedMutex a = std::move(*first);
    auto second = NamedMutex::open(name);
    require(second.has_value());
    NamedMutex b = std::move(*second);
    auto acquired = a.lock_for(0ms);
    require(acquired.has_value() && *acquired == MutexAcquire::acquired && a.owns_lock());
    auto repeated = a.lock_for(0ms);
    require(!repeated && repeated.error().code == ErrorCode::would_block);
    auto timeout = b.lock_for(25ms);
    require(timeout.has_value() && *timeout == MutexAcquire::timeout);

    std::stop_source stopped;
    stopped.request_stop();
    auto cancelled = b.lock_for(1s, stopped.get_token());
    require(!cancelled && cancelled.error().code == ErrorCode::interrupted);
    std::stop_source source;
    std::jthread canceller([&source] {
        std::this_thread::sleep_for(30ms);
        source.request_stop();
    });
    auto interrupted = b.lock_for(5s, source.get_token());
    require(!interrupted && interrupted.error().code == ErrorCode::interrupted);
    canceller.join();

    NamedMutex moved;
    moved = std::move(a);
    require(moved.valid() && moved.owns_lock() && !a.valid());
    require(moved.unlock().has_value());
    auto b_acquired = b.lock_for(0ms);
    require(b_acquired.has_value() && *b_acquired == MutexAcquire::acquired);
    b.close(); // owner-thread close releases the acquisition
    auto after_close = moved.lock_for(0ms);
    require(after_close.has_value() && *after_close == MutexAcquire::acquired);
    require(moved.unlock().has_value());
}

void test_abandonment() {
    auto name = local_name();
    auto created = NamedMutex::create(name);
    require(created.has_value());
    auto owner = std::make_shared<NamedMutex>(std::move(*created));
    std::jthread worker([owner] {
        auto result = owner->lock_for(1s);
        require(result.has_value() && *result == MutexAcquire::acquired);
        // The worker exits while owning the native mutex. Windows marks it abandoned.
    });
    worker.join();

    auto opened = NamedMutex::open(name);
    require(opened.has_value());
    NamedMutex recovery = std::move(*opened);
    auto result = recovery.lock_for(1s);
    require(result.has_value() && *result == MutexAcquire::acquired_after_owner_exit);
    require(recovery.owns_lock());
    // The protected application state may require recovery while this is held.
    require(recovery.unlock().has_value());
    owner->close();
}
} // namespace

int main() {
    auto invalid = NamedMutex::create("Global\\invalid");
    require(!invalid && invalid.error().code == ErrorCode::invalid_endpoint);
    test_contention_cancel_release_move();
    test_abandonment();
}
