// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/async_listener.hpp>

#include <chrono>
#include <filesystem>
#include <future>
#include <random>
#include <stop_token>
#include <thread>
#include <utility>

namespace {
using namespace std::chrono_literals;
using namespace cx::ipc;

Result<Endpoint> test_endpoint() {
    std::random_device random;
    const auto name = "cx-async-listener-" + std::to_string(random()) + "-" + std::to_string(random());
#ifdef _WIN32
    return Endpoint::named_pipe(name);
#else
    return Endpoint::unix_socket((std::filesystem::temp_directory_path() / name).string());
#endif
}

bool accept_connect() {
    auto endpoint = test_endpoint();
    if (!endpoint) return false;
    auto listener = AsyncListener::listen(*endpoint);
    if (!listener) return false;
    auto executor = cx::async::Executor::create(1, 2);
    if (!executor) return false;
    auto accepted = listener->try_accept(**executor, 3s);
    if (!accepted) return false;
    auto client = Connection::connect(*endpoint, ConnectOptions{3s, true});
    if (!client) return false;
    if (accepted->wait_for(3s) != std::future_status::ready) return false;
    auto server = accepted->get();
    return server && server->open();
}

bool busy_and_cancel() {
    auto endpoint = test_endpoint();
    if (!endpoint) return false;
    auto listener = AsyncListener::listen(*endpoint);
    if (!listener) return false;
    auto executor = cx::async::Executor::create(1, 2);
    if (!executor) return false;
    std::stop_source stop;
    auto first = listener->try_accept(**executor, 3s, stop.get_token());
    if (!first) return false;
    auto busy = listener->try_accept(**executor, 3s);
    if (busy || busy.error() != cx::async::ExecutorError::submission_failure) return false;
    stop.request_stop();
    if (first->wait_for(2s) != std::future_status::ready) return false;
    auto result = first->get();
    return !result && result.error().code == ErrorCode::interrupted;
}

bool submission_failure_and_cleanup() {
    auto endpoint = test_endpoint();
    if (!endpoint) return false;
    auto listener = AsyncListener::listen(*endpoint);
    if (!listener) return false;
    auto executor = cx::async::Executor::create(1, 1);
    if (!executor) return false;
    auto shut = (*executor)->shutdown();
    if (!shut) return false;
    auto failed = listener->try_accept(**executor, 1s);
    if (failed || failed.error() != cx::async::ExecutorError::closed) return false;
    listener->close();
    return !listener->open();
}
} // namespace

int main() {
    if (!accept_connect()) return 1;
    if (!busy_and_cancel()) return 2;
    if (!submission_failure_and_cleanup()) return 3;
    return 0;
}
