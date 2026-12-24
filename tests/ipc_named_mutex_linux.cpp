// SPDX-License-Identifier: Apache-2.0
#include "cx/ipc/named_mutex.hpp"

#ifdef __linux__
#include <cassert>
#include <chrono>
#include <cerrno>
#include <future>
#include <stop_token>
#include <string>
#include <thread>
#include <sys/wait.h>
#include <unistd.h>

using namespace cx::ipc;
using namespace std::chrono_literals;

namespace {
void creation_and_contention() {
    const auto name = "test-mutex-" + std::to_string(::getpid());
    auto owner = NamedMutex::create(name);
    assert(owner);
    auto duplicate = NamedMutex::create(name);
    assert(!duplicate && duplicate.error().code == ErrorCode::already_exists);
    auto peer = NamedMutex::open(name);
    assert(peer);
    auto acquired = owner->lock_for(0ms);
    assert(acquired && *acquired == MutexAcquire::acquired && owner->owns_lock());
    auto repeated = owner->lock_for(0ms);
    assert(!repeated);
    auto timed = peer->lock_for(25ms);
    assert(timed && *timed == MutexAcquire::timeout && !peer->owns_lock());
    std::stop_source stop;
    stop.request_stop();
    auto cancelled = peer->lock_for(1s, stop.get_token());
    assert(!cancelled && cancelled.error().code == ErrorCode::interrupted);
    auto released = owner->unlock();
    assert(released && !owner->owns_lock());
    auto next = peer->lock_for(0ms);
    assert(next && *next == MutexAcquire::acquired);
    auto release_peer = peer->unlock();
    assert(release_peer);
    auto extra = peer->unlock();
    assert(!extra);
    owner->close();
    auto missing = NamedMutex::open(name);
    assert(!missing && missing.error().code == ErrorCode::not_found);
    auto still_live = peer->lock_for(0ms);
    assert(still_live && *still_live == MutexAcquire::acquired);
    auto final_release = peer->unlock();
    assert(final_release);
}

void cancellation_while_waiting() {
    const auto name = "test-stop-" + std::to_string(::getpid());
    auto owner = NamedMutex::create(name);
    assert(owner);
    auto acquired = owner->lock_for(0ms);
    assert(acquired && *acquired == MutexAcquire::acquired);
    std::stop_source stop;
    std::promise<void> started;
    auto ready = started.get_future();
    std::thread waiter([&] {
        auto peer = NamedMutex::open(name);
        assert(peer);
        started.set_value();
        auto result = peer->lock_for(5s, stop.get_token());
        assert(!result && result.error().code == ErrorCode::interrupted);
        assert(!peer->owns_lock());
    });
    ready.wait();
    stop.request_stop();
    waiter.join();
    auto released = owner->unlock();
    assert(released);
}

void process_exit_recovery() {
    const auto name = "test-recovery-" + std::to_string(::getpid());
    auto owner = NamedMutex::create(name);
    assert(owner);
    const auto child = ::fork();
    assert(child >= 0);
    if (child == 0) {
        auto peer = NamedMutex::open(name);
        if (!peer) ::_exit(1);
        const auto acquired = peer->lock_for(0ms);
        ::_exit(acquired && *acquired == MutexAcquire::acquired ? 0 : 1);
    }
    int status = 0;
    pid_t waited;
    do { waited = ::waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
    assert(waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    const auto recovered = owner->lock_for(1s);
    assert(recovered && *recovered == MutexAcquire::acquired_after_owner_exit);
    assert(owner->owns_lock());
    const auto released = owner->unlock();
    assert(released);
}
} // namespace

int main() {
    creation_and_contention();
    cancellation_while_waiting();
    process_exit_recovery();
}
#endif
