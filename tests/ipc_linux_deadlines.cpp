// SPDX-License-Identifier: Apache-2.0
// Source-only Linux coverage for timed IPC operations; build with the project's test target.
#include "cx/ipc/endpoint.hpp"

#if defined(__linux__)
#include <array>
#include <cassert>
#include <chrono>
#include <stop_token>
#include <string>
#include <thread>
#include <unistd.h>

using namespace std::chrono_literals;

namespace {
cx::ipc::Endpoint local_endpoint() {
    const auto path = "/tmp/cx-ipc-deadline-" + std::to_string(static_cast<long long>(::getpid())) + ".sock";
    auto endpoint = cx::ipc::Endpoint::unix_socket(path);
    assert(endpoint);
    return *endpoint;
}

void read_timeout_and_cancel() {
    auto listener_result = cx::ipc::Listener::listen(local_endpoint());
    assert(listener_result);
    auto listener = std::move(*listener_result);
    auto client_result = cx::ipc::Connection::connect(local_endpoint());
    assert(client_result);
    auto client = std::move(*client_result);
    auto accepted_result = listener.accept_for(1s);
    assert(accepted_result);
    auto accepted = std::move(*accepted_result);

    std::array<std::byte, 1> buffer{};
    auto timeout = client.read_some_for(buffer, 30ms);
    assert(!timeout && timeout.error().code == cx::ipc::ErrorCode::timeout);

    std::stop_source source;
    std::jthread cancel([&] { std::this_thread::sleep_for(30ms); source.request_stop(); });
    auto stopped = client.read_some_for(buffer, 1s, source.get_token());
    assert(!stopped && stopped.error().code == cx::ipc::ErrorCode::interrupted);
}

void accept_timeout_cancel_and_success() {
    auto listener_result = cx::ipc::Listener::listen(local_endpoint());
    assert(listener_result);
    auto listener = std::move(*listener_result);
    auto timeout = listener.accept_for(20ms);
    assert(!timeout && timeout.error().code == cx::ipc::ErrorCode::timeout);

    std::stop_source source;
    std::jthread cancel([&] { std::this_thread::sleep_for(30ms); source.request_stop(); });
    auto stopped = listener.accept_for(1s, source.get_token());
    assert(!stopped && stopped.error().code == cx::ipc::ErrorCode::interrupted);

    std::jthread connector([endpoint = local_endpoint()] {
        std::this_thread::sleep_for(30ms);
        auto connection = cx::ipc::Connection::connect(endpoint);
        assert(connection);
    });
    auto accepted_result = listener.accept_for(1s);
    assert(accepted_result);
    auto accepted = std::move(*accepted_result);
}

void read_write_success() {
    auto listener_result = cx::ipc::Listener::listen(local_endpoint());
    assert(listener_result);
    auto listener = std::move(*listener_result);
    std::jthread connector([endpoint = local_endpoint()] {
        auto connection = cx::ipc::Connection::connect(endpoint);
        assert(connection);
        const std::array<std::byte, 1> sent{std::byte{0x2a}};
        auto written = connection->write_some_for(sent, 1s);
        assert(written && *written == sent.size());
    });
    auto accepted_result = listener.accept_for(1s);
    assert(accepted_result);
    auto accepted = std::move(*accepted_result);
    std::array<std::byte, 1> received{};
    auto count = accepted.read_some_for(received, 1s);
    assert(count && *count == 1 && received[0] == std::byte{0x2a});
}
} // namespace

int main() {
    read_timeout_and_cancel();
    accept_timeout_cancel_and_success();
    read_write_success();
}
#else
#error "ipc_linux_deadlines.cpp is Linux-only"
#endif
