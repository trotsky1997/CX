// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_ipc_control.hpp>

#include <chrono>
#include <random>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <utility>

namespace {
using namespace std::chrono_literals;
using cx::api::WorkerControlOwner;
using cx::api::WorkerControlPeer;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class T>
T take(cx::ipc::Result<T> result) {
    if (!result) throw std::runtime_error(result.error().operation + ": " + result.error().message);
    return std::move(*result);
}

void require_signal(cx::ipc::Result<void> result) {
    if (!result) throw std::runtime_error(result.error().operation + ": " + result.error().message);
}

std::string unique_prefix() {
    std::random_device random;
    return "cx_test_" + std::to_string(random()) + "_" + std::to_string(random());
}

void exercise_group(const std::string& prefix) {
    auto owner = take(WorkerControlOwner::create(prefix, 3));
    auto first = take(WorkerControlPeer::open(prefix, 0));
    auto second = take(WorkerControlPeer::open(prefix, 1));
    auto third = take(WorkerControlPeer::open(prefix, 2));

    require(!take(owner.wait_ready(0, 2ms)), "Unready worker must time out");
    require(!take(first.wait_for_stop(2ms)), "Stop must initially time out");
    require(!owner.wait_ready(3, 0ms), "Invalid owner index must fail");
    require(!WorkerControlPeer::open(prefix, 3), "Missing worker must fail to open");
    require(!WorkerControlOwner::create(prefix, 3), "Duplicate owner must fail");

    const auto bound = cx::net::Endpoint::from_ipv4({std::byte{127}, std::byte{}, std::byte{}, std::byte{1}}, 4321);
    require(!take(owner.ready_endpoint(1)), "Endpoint is absent before readiness");
    require_signal(second.mark_ready(bound));
    require(take(owner.ready_endpoint(1)) == bound, "Published endpoint is retained");
    require(!second.mark_ready(bound), "Endpoint is published just once");
    require(take(owner.wait_ready(1, 100ms)), "Second worker must be ready");
    require(!take(owner.wait_ready(0, 2ms)), "First worker must remain unready");
    require_signal(first.mark_ready());
    require(!take(owner.wait_ready(2, 2ms)), "Third worker must remain unready");
    require_signal(third.mark_ready());
    for (std::size_t i = 0; i < 3; ++i) {
        require(take(owner.wait_ready(i, 100ms)), "Each worker must be ready");
        require(take(owner.wait_ready(i, 0ms)), "Readiness must remain signalled");
    }

    auto moved_owner = std::move(owner);
    auto moved_peer = std::move(second);
    require_signal(moved_owner.request_stop());
    require(take(third.wait_for_stop(100ms)), "Third worker must observe stop");
    require(take(first.wait_for_stop(100ms)), "First worker must observe stop");
    require(take(moved_peer.wait_for_stop(100ms)), "Second worker must observe stop");
    require_signal(moved_owner.request_stop());
    require(take(first.wait_for_stop(0ms)), "Stop must remain signalled");
}

void exercise_cancellation() {
    const auto prefix = unique_prefix();
    auto owner = take(WorkerControlOwner::create(prefix, 1));
    auto peer = take(WorkerControlPeer::open(prefix, 0));
    std::stop_source cancellation;
    cancellation.request_stop();
    auto ready = owner.wait_ready(0, 1s, cancellation.get_token());
    require(!ready && ready.error().code == cx::ipc::ErrorCode::interrupted,
            "Cancelled readiness wait must report interruption");
    auto stop = peer.wait_for_stop(1s, cancellation.get_token());
    require(!stop && stop.error().code == cx::ipc::ErrorCode::interrupted,
            "Cancelled stop wait must report interruption");
}

} // namespace

int main() {
    require(!WorkerControlOwner::create("", 1), "Empty prefix must fail");
    require(!WorkerControlOwner::create("bad/name", 1), "Invalid prefix must fail");
    require(!WorkerControlOwner::create(std::string(49, 'a'), 1), "Long prefix must fail");
    require(!WorkerControlOwner::create("valid", 0), "Zero count must fail");
    require(!WorkerControlOwner::create("valid", cx::api::max_worker_control_workers + 1),
            "Excessive count must fail");
    require(!WorkerControlPeer::open("valid", cx::api::max_worker_control_workers),
            "Excessive index must fail");
    require(!WorkerControlPeer::open("bad/name", 0), "Invalid peer prefix must fail");

    const auto prefix = unique_prefix();
    exercise_group(prefix);
    exercise_group(prefix);
    exercise_cancellation();
}
