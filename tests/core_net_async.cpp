// SPDX-License-Identifier: Apache-2.0

#include "cx/async/executor.hpp"
#include "cx/net/async.hpp"

#include <array>
#include <cassert>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <future>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace {

class Gate {
public:
    void arrive_and_wait() {
        std::unique_lock lock(mutex_);
        arrived_ = true;
        changed_.notify_all();
        changed_.wait(lock, [this] { return released_; });
    }

    void wait_until_arrived() {
        std::unique_lock lock(mutex_);
        changed_.wait(lock, [this] { return arrived_; });
    }

    void release() {
        {
            std::lock_guard lock(mutex_);
            released_ = true;
        }
        changed_.notify_all();
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    bool arrived_ = false;
    bool released_ = false;
};

void test_owned_host_survives_submission() {
    auto created = cx::async::Executor::create(1, 2);
    assert(created);
    auto executor = std::move(*created);

    Gate gate;
    auto blocker = executor->try_submit([&gate](std::stop_token) {
        gate.arrive_and_wait();
        return 7;
    });
    assert(blocker);
    gate.wait_until_arrived();

    std::string temporary_host = "localhost";
    auto submitted = cx::net::submit_resolve(*executor, std::string(temporary_host), 80);
    assert(submitted);
    temporary_host.assign("destroyed caller storage");

    gate.release();
    assert(blocker->get() == 7);
    auto resolved = submitted->get();
    assert(resolved);
    assert(!resolved->endpoints.empty());
    assert(executor->shutdown());
}

void test_queued_job_runs_after_request_stop() {
    auto created = cx::async::Executor::create(1, 2);
    assert(created);
    auto executor = std::move(*created);

    Gate gate;
    auto blocker = executor->try_submit([&gate](std::stop_token) {
        gate.arrive_and_wait();
        return 1;
    });
    assert(blocker);
    gate.wait_until_arrived();

    // An invalid host deterministically yields a normal resolver error once dequeued.
    auto queued = cx::net::submit_resolve(*executor, std::string("bad host name"), 80);
    assert(queued);
    executor->request_stop();
    gate.release();

    assert(blocker->get() == 1);
    auto resolution = queued->get();
    assert(!resolution);
    assert(resolution.error().code == cx::net::ResolveErrorCode::invalid_host);
    assert(executor->shutdown());
}

void test_closed_executor_rejects_network_submission() {
    auto created = cx::async::Executor::create(1, 1);
    assert(created);
    auto executor = std::move(*created);
    assert(executor->shutdown());

    auto endpoint = cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 9);
    auto submitted = cx::net::submit_connect(*executor, endpoint);
    assert(!submitted);
    assert(submitted.error() == cx::async::ExecutorError::closed);
}

void test_loopback_connect_and_error_propagation() {
    const auto loopback = cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0);
    auto listener_result = cx::net::listen(loopback);
    assert(listener_result);
    auto listener = std::move(*listener_result);
    auto local = listener.local_endpoint();
    assert(local);
    assert(local->port() != 0);

    auto created = cx::async::Executor::create(1, 1);
    assert(created);
    auto executor = std::move(*created);
    auto submitted = cx::net::submit_connect(*executor, *local);
    assert(submitted);

    auto accepted = listener.accept();
    assert(accepted);
    auto connected = submitted->get();
    assert(connected);

    auto client = std::move(*connected);
    auto server = std::move(*accepted);
    assert(client.close());
    assert(server.close());
    assert(listener.close());
    assert(executor->shutdown());

    // A refused loopback connection should retain the underlying network error.
    auto refused_endpoint = cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, local->port());
    auto failed = cx::net::connect(refused_endpoint);
    assert(!failed);
    assert(failed.error().code != cx::net::NetErrorCode::none);
}

} // namespace

int main() {
    test_owned_host_survives_submission();
    test_queued_job_runs_after_request_stop();
    test_closed_executor_rejects_network_submission();
    test_loopback_connect_and_error_propagation();
    return 0;
}
