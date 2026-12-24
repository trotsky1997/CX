// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/ipc/endpoint.hpp>
#include <cx/ipc/frame.hpp>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace ipc_echo {
inline constexpr std::size_t max_message_bytes = 4096;
inline constexpr auto timeout = std::chrono::seconds{5};

inline int fail(const cx::ipc::Error& error) {
    std::cerr << error.operation << ": " << error.message << '\n';
    return 1;
}

// Accept a logical name only. The Unix address is a local filesystem path.
inline cx::ipc::Result<cx::ipc::Endpoint> make_endpoint(std::string_view name) {
#ifdef _WIN32
    return cx::ipc::Endpoint::named_pipe(name);
#else
    const auto path = std::filesystem::temp_directory_path() / std::string{name};
    return cx::ipc::Endpoint::unix_socket(path.string());
#endif
}

inline cx::Buffer payload(std::string_view text) {
    const auto bytes = std::as_bytes(std::span{text.data(), text.size()});
    return cx::Buffer::copy(cx::Bytes{bytes.data(), bytes.size()});
}

inline int request(const cx::ipc::Endpoint& endpoint) {
    auto connection = cx::ipc::Connection::connect(endpoint);
    if (!connection) return fail(connection.error());
    cx::ipc::MessageStream stream{std::move(connection).value(), {max_message_bytes, 4}};

    cx::ipc::Frame frame;
    frame.kind = cx::ipc::FrameKind::request;
    frame.format = cx::ipc::PayloadFormat::bytes;
    frame.id = 1;
    frame.payload = payload("hello");
    auto sent = stream.send_for(frame, timeout);
    if (!sent) return fail(sent.error());

    auto received = stream.receive_for(timeout);
    if (!received) return fail(received.error());
    if (!received.value() || received.value()->kind != cx::ipc::FrameKind::response ||
        received.value()->format != cx::ipc::PayloadFormat::bytes ||
        received.value()->id != frame.id || received.value()->payload.size() > max_message_bytes) {
        std::cerr << "expected a bounded response for request 1\n";
        return 1;
    }
    const auto bytes = received.value()->payload.bytes();
    if (!bytes.empty())
        std::cout.write(reinterpret_cast<const char*>(bytes.data()),
                        static_cast<std::streamsize>(bytes.size()));
    std::cout << '\n';
    stream.close();
    return 0;
}

// Serve one request on the same local endpoint and echo its payload.
inline int serve(const cx::ipc::Endpoint& endpoint) {
    auto listener = cx::ipc::Listener::listen(endpoint);
    if (!listener) return fail(listener.error());
    auto connection = listener.value().accept();
    if (!connection) return fail(connection.error());
    cx::ipc::MessageStream stream{std::move(connection).value(), {max_message_bytes, 4}};
    auto received = stream.receive_for(timeout);
    if (!received) return fail(received.error());
    if (!received.value() || received.value()->kind != cx::ipc::FrameKind::request ||
        received.value()->format != cx::ipc::PayloadFormat::bytes ||
        received.value()->payload.size() > max_message_bytes) {
        std::cerr << "expected one bounded byte request\n";
        return 1;
    }
    auto reply = std::move(*received.value());
    reply.kind = cx::ipc::FrameKind::response;
    auto sent = stream.send_for(reply, timeout);
    if (!sent) return fail(sent.error());
    stream.close();
    listener.value().close();
    return 0;
}

inline int run(const char* name) {
    const std::string_view logical_name{name};
    if (logical_name.empty() || logical_name.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != std::string_view::npos) {
        std::cerr << "expected a local logical endpoint name\n";
        return 2;
    }
    auto endpoint = make_endpoint(logical_name);
    if (!endpoint) return fail(endpoint.error());
    return request(endpoint.value());
}
} // namespace ipc_echo
