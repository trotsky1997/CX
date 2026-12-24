// SPDX-License-Identifier: Apache-2.0
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cx/ipc/endpoint.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <stop_token>
#include <string>
#include <thread>

namespace {
using namespace std::chrono_literals;
using namespace cx::ipc;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "IPC deadline test failed: %s\n", message);
        std::abort();
    }
}

template<class T>
T take(Result<T> result) {
    if (!result) {
        std::fprintf(stderr, "%s: %s\n", result.error().operation.c_str(), result.error().message.c_str());
        std::abort();
    }
    return std::move(*result);
}

template<class T>
void expect_error(const Result<T>& result, ErrorCode code, const char* message) {
    require(!result && result.error().code == code, message);
}

// Only this test's own local pipe is used. The worker requests stop without
// accessing the connection or listener owned by the calling thread.
template<class Operation>
void expect_cancellation(Operation operation, const char* message) {
    std::stop_source source;
    std::jthread worker([&] {
        std::this_thread::sleep_for(50ms);
        source.request_stop();
    });
    auto result = operation(source.get_token());
    expect_error(result, ErrorCode::interrupted, message);
}

void run_deadline_tests() {
    auto name = std::string("deadline-test-") + std::to_string(::GetCurrentProcessId()) + "-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    auto endpoint = take(Endpoint::named_pipe(name));
    auto listener = take(Listener::listen(endpoint));

    expect_error(listener.accept_for(-1ms), ErrorCode::system, "negative accept timeout");
    expect_error(listener.accept_for(30ms), ErrorCode::timeout, "accept timeout");
    expect_cancellation([&](std::stop_token stop) { return listener.accept_for(5s, stop); }, "accept cancellation");
    std::stop_source stopped;
    stopped.request_stop();
    expect_error(listener.accept_for(1s, stopped.get_token()), ErrorCode::interrupted, "pre-cancelled accept");

    auto client = take(Connection::connect(endpoint));
    auto server = take(listener.accept_for(2s));
    std::array<std::byte, 8> buffer{};
    const std::array<std::byte, 3> payload{std::byte{1}, std::byte{2}, std::byte{3}};
    expect_error(server.read_some_for(buffer, -1ms), ErrorCode::system, "negative read timeout");
    expect_error(server.read_some_for(buffer, 30ms), ErrorCode::timeout, "read timeout");
    expect_cancellation([&](std::stop_token stop) { return server.read_some_for(buffer, 5s, stop); }, "read cancellation");
    expect_error(client.write_some_for(payload, -1ms), ErrorCode::system, "negative write timeout");
    expect_error(client.write_some_for(payload, 1s, stopped.get_token()), ErrorCode::interrupted, "pre-cancelled write");

    auto written = take(client.write_some_for(payload, 2s));
    require(written > 0 && written <= payload.size(), "write count");
    std::size_t received = 0;
    while (received < written) {
        auto count = take(server.read_some_for(::cx::MutableBytes(buffer).subspan(received, written - received), 2s));
        require(count > 0 && count <= written - received, "read count");
        received += count;
    }
    for (std::size_t i = 0; i < received; ++i) require(buffer[i] == payload[i], "payload");

    // A large write to an undrained pipe exercises pending writes. Windows may
    // report a partial transfer, which remains valid progress.
    auto large = ::cx::Buffer::with_size(4 * 1024 * 1024);
    auto blocked = client.write_some_for(large.bytes(), 30ms);
    require((blocked && *blocked > 0 && *blocked <= large.size()) ||
            (!blocked && blocked.error().code == ErrorCode::timeout), "write timeout or partial progress");
    if (!blocked) {
        expect_cancellation([&](std::stop_token stop) {
            return client.write_some_for(large.bytes(), 5s, stop);
        }, "write cancellation");
    }
    server.close();
    client.close();

    // Acceptance remains usable after timeout and cancellation. Blocking APIs
    // share the same overlapped implementation.
    auto second_client = take(Connection::connect(endpoint));
    auto second_server = take(listener.accept());
    require(take(second_client.write_some(payload)) > 0, "blocking write");
    require(take(second_server.read_some(buffer)) > 0, "blocking read");
    second_client.close();
    require(take(second_server.read_some_for(buffer, 2s)) == 0, "broken pipe EOF");
    listener.close();
}
} // namespace

int main() {
    run_deadline_tests();
    return 0;
}
#endif
