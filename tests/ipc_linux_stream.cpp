// SPDX-License-Identifier: Apache-2.0
// Source-only Linux stream socket unit. No test runner is required by this file.
#include <cx/ipc/endpoint.hpp>

#if defined(__linux__)
#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <unistd.h>

namespace {
void ipc_linux_stream_source_unit() {
    const auto path = std::filesystem::temp_directory_path() /
        ("cx-ipc-" + std::to_string(::getpid()) + ".sock");
    const auto ep = cx::ipc::Endpoint::unix_socket(path.string());
    assert(ep);
    auto listener_result = cx::ipc::Listener::listen(*ep);
    assert(listener_result);
    auto listener = std::move(*listener_result);
    cx::ipc::Result<void> server_result;
    std::thread server([&] {
        auto accepted = listener.accept();
        assert(accepted);
        auto connection = std::move(*accepted);
        auto peer = connection.peer();
        assert(peer && peer->user_id.has_value());
        std::array<std::byte, 4> received{};
        auto count = connection.read_some(received);
        assert(count && *count == 4);
        assert(connection.write_some(cx::Bytes{received.data(), received.size()}));
        connection.close();
    });
    auto client_result = cx::ipc::Connection::connect(*ep, {std::chrono::seconds(2), true});
    assert(client_result);
    auto client = std::move(*client_result);
    const std::array<std::byte, 4> payload{std::byte{'t'}, std::byte{'e'}, std::byte{'s'}, std::byte{'t'}};
    auto sent = client.write_some(payload);
    assert(sent && *sent == payload.size());
    std::array<std::byte, 8> response{};
    auto got = client.read_some(response);
    assert(got && *got == payload.size());
    auto eof = client.read_some(response);
    assert(eof && *eof == 0);
    server.join();
    client.close();
    listener.close();
    assert(!listener.open());
}
} // namespace
#endif
