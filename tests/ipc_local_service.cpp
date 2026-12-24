// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/local_service.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <future>
#include <random>
#include <thread>
#include <utility>

namespace {
using namespace cx::ipc;
using namespace std::chrono_literals;

Result<Endpoint> temporary_endpoint() {
    std::random_device random;
    const auto name = "cx-svc-" + std::to_string(random()) + "-" + std::to_string(random());
#ifdef _WIN32
    return Endpoint::named_pipe(name);
#else
    return Endpoint::unix_socket((std::filesystem::temp_directory_path() / name).string());
#endif
}

bool exchange(const Endpoint& endpoint) {
    auto connection = Connection::connect(endpoint, ConnectOptions{3s});
    if (!connection) return false;
    std::array<std::byte, 1> data{std::byte{42}};
    auto written = connection->write_some_for(data, 3s);
    if (!written || *written != 1) return false;
    data[0] = std::byte{0};
    auto read = connection->read_some_for(data, 3s);
    return read && *read == 1 && data[0] == std::byte{42};
}

bool bounded_service() {
    auto endpoint = temporary_endpoint();
    auto executor = cx::async::Executor::create(2, 4);
    if (!endpoint || !executor) return false;
    auto listener = Listener::listen(*endpoint, ListenOptions{16, true});
    if (!listener) return false;
    auto handler = [](Connection& connection, std::stop_token stop,
                      ServiceClock::time_point) -> Result<void> {
        std::array<std::byte, 1> data{};
        auto read = connection.read_some_for(data, 3s, stop);
        if (!read) return std::unexpected(read.error());
        if (*read != 1) return std::unexpected(Error{ErrorCode::closed, "echo", "EOF"});
        auto written = connection.write_some_for(data, 3s, stop);
        if (!written) return std::unexpected(written.error());
        if (*written != 1) return std::unexpected(Error{ErrorCode::closed, "echo", "Short write"});
        return {};
    };
    std::promise<Result<LocalServiceReport>> promise;
    auto done = promise.get_future();
    std::jthread server([listener = std::move(*listener), &executor, &promise, handler]
                        (std::stop_token stop) mutable {
        LocalServiceOptions options{2, 1, ServiceClock::now() + 8s};
        promise.set_value(serve_local(std::move(listener), **executor, handler, options, stop));
    });
    const bool first = exchange(*endpoint);
    const bool second = exchange(*endpoint);
    auto result = done.get();
    server.join();
    auto extra = Connection::connect(*endpoint, ConnectOptions{100ms});
    return first && second && result && result->exit == ServiceExit::limit &&
           result->accepted == 2 && result->completed == 2 && result->errors.empty() && !extra;
}

bool cancellation() {
    auto endpoint = temporary_endpoint();
    auto executor = cx::async::Executor::create(1, 2);
    if (!endpoint || !executor) return false;
    auto listener = Listener::listen(*endpoint, ListenOptions{16, true});
    if (!listener) return false;
    std::promise<void> started;
    auto ready = started.get_future();
    std::promise<Result<LocalServiceReport>> promise;
    auto done = promise.get_future();
    std::jthread server([listener = std::move(*listener), &executor, &started, &promise]
                        (std::stop_token stop) mutable {
        auto handler = [&started](Connection& connection, std::stop_token token,
                                  ServiceClock::time_point) -> Result<void> {
            started.set_value();
            std::array<std::byte, 1> data{};
            while (!token.stop_requested()) {
                auto read = connection.read_some_for(data, 25ms, token);
                if (read) return {};
                if (read.error().code != ErrorCode::timeout &&
                    read.error().code != ErrorCode::would_block) break;
            }
            return {};
        };
        LocalServiceOptions options{4, 2, ServiceClock::now() + 6s};
        promise.set_value(serve_local(std::move(listener), **executor, handler, options, stop));
    });
    auto client = Connection::connect(*endpoint, ConnectOptions{3s});
    if (!client) return false;
    if (ready.wait_for(3s) != std::future_status::ready) return false;
    server.request_stop();
    if (done.wait_for(3s) != std::future_status::ready) return false;
    auto result = done.get();
    server.join();
    std::array<std::byte, 1> data{};
    auto read = client->read_some_for(data, 1s);
    return result && result->exit == ServiceExit::stopped && result->accepted == 1 &&
           result->completed == 1 && result->errors.empty() && (!read || *read == 0);
}

bool deadline() {
    auto endpoint = temporary_endpoint();
    auto executor = cx::async::Executor::create(1, 1);
    if (!endpoint || !executor) return false;
    auto listener = Listener::listen(*endpoint, ListenOptions{16, true});
    if (!listener) return false;
    auto handler = [](Connection&, std::stop_token, ServiceClock::time_point) -> Result<void> {
        return {};
    };
    auto result = serve_local(std::move(*listener), **executor, handler,
                              LocalServiceOptions{1, 1, ServiceClock::now() + 100ms});
    return result && result->exit == ServiceExit::deadline && result->accepted == 0 &&
           result->completed == 0 && result->errors.empty();
}
} // namespace

int main() {
    if (!bounded_service()) return 1;
    if (!cancellation()) return 2;
    if (!deadline()) return 3;
    return 0;
}
