// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/endpoint.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

#if defined(_WIN32)
#include <process.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

namespace {
using namespace std::chrono_literals;
constexpr auto timeout = 5s;

[[noreturn]] void fail(const cx::ipc::Error& error) {
    throw std::runtime_error(error.operation + ": " + error.message +
                             " (native code " + std::to_string(error.native_code) + ")");
}

template<class T>
T take(cx::ipc::Result<T> result) {
    if (!result) fail(result.error());
    return std::move(*result);
}

void send_all(cx::ipc::Connection& connection, cx::Bytes bytes) {
    while (!bytes.empty()) {
        const auto count = take(connection.write_some_for(bytes, timeout));
        if (count == 0 || count > bytes.size())
            throw std::runtime_error("Incomplete stream write");
        bytes = bytes.subspan(count);
    }
}

void receive_all(cx::ipc::Connection& connection, cx::MutableBytes bytes) {
    while (!bytes.empty()) {
        const auto count = take(connection.read_some_for(bytes, timeout));
        if (count == 0 || count > bytes.size())
            throw std::runtime_error("Unexpected end of stream");
        bytes = bytes.subspan(count);
    }
}

#if defined(__linux__)
class TemporaryDirectory {
    std::filesystem::path path_;
public:
    explicit TemporaryDirectory(const std::string& suffix) {
        auto pattern = (std::filesystem::absolute(std::filesystem::temp_directory_path()) /
                        ("cx-ipc-" + suffix + "-XXXXXX")).string();
        // mkdtemp creates a private directory atomically.
        if (!::mkdtemp(pattern.data()))
            throw std::runtime_error("Cannot create private temporary directory");
        path_ = std::move(pattern);
    }
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove(path_, ignored);
    }
    const std::filesystem::path& path() const noexcept { return path_; }
};
#endif

void run() {
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
#if defined(_WIN32)
    const auto suffix = std::to_string(::_getpid()) + "-" + std::to_string(tick);
    auto endpoint = take(cx::ipc::Endpoint::named_pipe("cx-ipc-" + suffix));
#elif defined(__linux__)
    const auto suffix = std::to_string(::getpid()) + "-" + std::to_string(tick);
    TemporaryDirectory directory(suffix);
    auto endpoint = take(cx::ipc::Endpoint::unix_socket((directory.path() / "stream.sock").string()));
#else
    throw std::runtime_error("This example requires Windows or Linux");
#endif
#if defined(_WIN32) || defined(__linux__)
    auto listener = take(cx::ipc::Listener::listen(endpoint));
    auto client = take(cx::ipc::Connection::connect(endpoint, {timeout, true}));
    auto server = take(listener.accept_for(timeout));

    // Both ends run in this process. The fixed-size message fits in the local
    // stream buffer, so the exchange needs no worker thread.
    constexpr std::array<std::byte, 4> request{
        std::byte{0}, std::byte{42}, std::byte{255}, std::byte{7}};
    std::array<std::byte, request.size()> received{};
    send_all(client, request);
    receive_all(server, received);
    if (received != request) throw std::runtime_error("Request mismatch");
    send_all(server, received);
    std::array<std::byte, request.size()> reply{};
    receive_all(client, reply);
    if (reply != request) throw std::runtime_error("Reply mismatch");
#endif
}
} // namespace

int main() {
    try {
        run();
        std::cout << "Local IPC request/reply succeeded\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Local IPC failed: " << error.what() << '\n';
        return 1;
    }
}
