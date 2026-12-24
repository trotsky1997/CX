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
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::abort();
    }
}
void send_bytes(cx::ipc::Connection& connection, cx::Bytes bytes) {
    while (!bytes.empty()) {
        auto n = connection.write_some(bytes);
        require(n && *n > 0 && *n <= bytes.size(), "write failed");
        bytes = bytes.subspan(*n);
    }
}
void receive_bytes(cx::ipc::Connection& connection, cx::MutableBytes bytes) {
    while (!bytes.empty()) {
        auto n = connection.read_some(bytes);
        require(n && *n > 0 && *n <= bytes.size(), "read failed");
        bytes = bytes.subspan(*n);
    }
}
}

int main() {
    using namespace cx::ipc;
    const auto name = "stream-test-" + std::to_string(::GetCurrentProcessId()) + "-" +
                      std::to_string(::GetTickCount64());
    auto endpoint = Endpoint::named_pipe(name);
    require(endpoint.has_value(), "endpoint creation failed");
    auto bound = Listener::listen(*endpoint);
    require(bound.has_value(), "listen failed");
    Listener listener = std::move(*bound);
    require(!bound->open() && listener.open(), "listener move failed");
    auto duplicate = Listener::listen(*endpoint);
    require(!duplicate && duplicate.error().code == ErrorCode::already_exists, "duplicate bind succeeded");
    auto unsupported = Connection::connect(Endpoint{EndpointKind::unix_socket, "/unused"});
    require(!unsupported && unsupported.error().code == ErrorCode::unsupported, "unsupported endpoint accepted");

    const std::array<std::byte, 4> payload{std::byte{0}, std::byte{42}, std::byte{255}, std::byte{7}};
    for (int i = 0; i < 3; ++i) {
        auto connected = Connection::connect(*endpoint);
        require(connected.has_value(), "connect failed");
        Connection client = std::move(*connected);
        auto accepted = listener.accept();
        require(accepted.has_value(), "accept failed");
        Connection server = std::move(*accepted);
        require(!connected->open() && !accepted->open(), "connection move failed");
        auto client_peer = client.peer();
        auto server_peer = server.peer();
        const auto pid = static_cast<std::uint64_t>(::GetCurrentProcessId());
        require(client_peer && client_peer->process_id == pid, "server PID mismatch");
        require(server_peer && server_peer->process_id == pid, "client PID mismatch");
        send_bytes(client, cx::Bytes(payload).first(2));
        send_bytes(client, cx::Bytes(payload).subspan(2));
        std::array<std::byte, 4> received{};
        receive_bytes(server, cx::MutableBytes(received).first(1));
        receive_bytes(server, cx::MutableBytes(received).subspan(1));
        require(received == payload, "request mismatch");
        send_bytes(server, received);
        std::array<std::byte, 4> reply{};
        receive_bytes(client, reply);
        require(reply == payload, "reply mismatch");
        client.close();
        auto eof = server.read_some(received);
        require(eof && *eof == 0, "expected EOF");
        server.close();
        require(!server.open() && !server.read_some(received), "closed stream accepted read");
    }
    listener.close();
    require(!listener.open() && !listener.accept(), "closed listener accepted connection");
    return 0;
}
#endif
