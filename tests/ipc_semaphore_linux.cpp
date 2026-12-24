// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/semaphore.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <string>
#include <thread>
#include <unistd.h>

using namespace std::chrono_literals;

int main() {
    static std::atomic<unsigned long> sequence{0};
    const auto name = "test-" + std::to_string(static_cast<unsigned long>(::getpid())) + "-" +
                      std::to_string(sequence.fetch_add(1));

    auto made = cx::ipc::NamedSemaphore::create(name, 0, SEM_VALUE_MAX);
    assert(made);
    auto owner = std::move(*made);
    auto opened = cx::ipc::NamedSemaphore::open(name, SEM_VALUE_MAX);
    assert(opened);
    auto peer = std::move(*opened);

    auto timed_out = peer.wait_for(30ms);
    assert(timed_out && !*timed_out);

    std::stop_source cancellation;
    std::jthread canceller([&] {
        std::this_thread::sleep_for(20ms);
        cancellation.request_stop();
    });
    auto cancelled = peer.wait_for(2s, cancellation.get_token());
    assert(!cancelled && cancelled.error().code == cx::ipc::ErrorCode::interrupted);

    auto posted = owner.post();
    assert(posted);
    auto acquired = peer.wait_for(100ms);
    assert(acquired && *acquired);

    peer.close();
    owner.close();
    auto absent = cx::ipc::NamedSemaphore::open(name, SEM_VALUE_MAX);
    assert(!absent && absent.error().code == cx::ipc::ErrorCode::not_found);
}
