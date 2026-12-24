// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdap_ipc.hpp"
#include "cxdbg_test_engine.hpp"
#include <iostream>
#include <sstream>

#if CX_HAS_IPC
#include "../src/editor_ipc.hpp"
#include <array>
#include <future>
#include <random>
#include <utility>

namespace {
using namespace cx;
using namespace cx::debug;
using namespace cx::debug::test;

void send_bytes(ipc::Connection& connection, const string& bytes) {
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        auto result = connection.write_some_for(::cx::Bytes(
            reinterpret_cast<const std::byte*>(bytes.data() + offset), bytes.size() - offset),
            std::chrono::seconds(5));
        require(result && *result > 0 && *result <= bytes.size() - offset, "local write");
        offset += *result;
    }
}

string frame(const Json& message) {
    std::ostringstream out;
    editor::write_message(out, message);
    return out.str();
}

void local_session(const Path& temp_root) {
    std::random_device random;
    const auto name = "cxdap-test-" + std::to_string(random()) + "-" + std::to_string(random());
#ifdef _WIN32
    const auto address = name;
#else
    const auto address = u8(fs::absolute(temp_root) / name);
#endif
    auto endpoint = editor::local_protocol_endpoint(address);
    require(static_cast<bool>(endpoint), "local endpoint");
    ipc::ListenOptions options;
    options.same_user = true;
    options.backlog = 1;
    auto bound = ipc::Listener::listen(*endpoint, options);
    require(static_cast<bool>(bound), "local listener");
    auto listener = std::move(*bound);
    auto client = std::async(std::launch::async, [endpoint = *endpoint] {
        ipc::ConnectOptions options;
        options.same_user = true;
        options.timeout = std::chrono::seconds(5);
        auto connected = ipc::Connection::connect(endpoint, options);
        require(static_cast<bool>(connected), "local connection");
        auto connection = std::move(*connected);
        const auto initialize = frame(request(1, "initialize"));
        send_bytes(connection, initialize.substr(0, 9));
        send_bytes(connection, initialize.substr(9));
        send_bytes(connection, frame(request(2, "disconnect")));
        string received;
        std::array<char, 8192> bytes{};
        for (;;) {
            auto count = connection.read_some_for(::cx::MutableBytes(
                reinterpret_cast<std::byte*>(bytes.data()), bytes.size()), std::chrono::seconds(5));
            require(static_cast<bool>(count), "local read");
            if (!*count) break;
            require(*count <= bytes.size(), "bounded local read");
            received.append(bytes.data(), *count);
        }
        return received;
    });
    auto accepted = listener.accept_for(std::chrono::seconds(5));
    require(static_cast<bool>(accepted), "local accept");
    auto engine = std::make_unique<EngineFixture>();
    auto* fixture = engine.get();
    DapSession session(std::move(engine), temp_root);
    const auto status = serve_dap_connection(session, std::move(*accepted));
    const auto received = client.get();
    require(status == 0 && session.finished(), "DAP disconnect completes session");
    require(fixture->launches == 0, "no debug target launched");
    std::istringstream input(received);
    bool initialized = false, disconnected = false;
    while (auto message = editor::read_message(input)) {
        if (message->value("type", string{}) != "response") continue;
        const auto command = message->value("command", string{});
        if (command == "initialize") initialized = message->value("success", false);
        if (command == "disconnect") disconnected = message->value("success", false);
    }
    require(initialized && disconnected, "framed DAP responses received");
}
}
#endif

int main(int argc, char** argv) {
    try {
#if CX_HAS_IPC
        if (argc != 2) {
            std::cerr << "Provide an existing local test temporary root\n";
            return 1;
        }
        const auto root = cx::fs::absolute(cx::path(argv[1]));
        require(cx::fs::is_directory(root), "test temporary root exists");
        local_session(root);
#else
        (void)argc;
        (void)argv;
#endif
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
