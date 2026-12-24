// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/endpoint.hpp>
#include <cx/ipc/frame.hpp>

#include <array>
#include <cstddef>
#include <iostream>
#include <span>
#include <string>
#include <string_view>

namespace {
constexpr std::size_t max_message_bytes = 4096;

int fail(const cx::ipc::Error& error) {
    std::cerr << error.operation << ": " << error.message << '\n';
    return 1;
}

cx::ipc::Result<cx::ipc::Endpoint> make_endpoint(std::string_view address) {
#ifdef _WIN32
    return cx::ipc::Endpoint::named_pipe(address);
#else
    return cx::ipc::Endpoint::unix_socket(address);
#endif
}

cx::Buffer make_payload(std::string_view text) {
    const auto bytes = std::as_bytes(std::span{text.data(), text.size()});
    return cx::Buffer::copy(cx::Bytes{bytes.data(), bytes.size()});
}

std::string_view as_text(const cx::Buffer& payload) {
    const auto bytes = payload.bytes();
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

int run_server(const cx::ipc::Endpoint& endpoint) {
    auto listener = cx::ipc::Listener::listen(endpoint);
    if (!listener) return fail(listener.error());

    auto connection = listener.value().accept();
    if (!connection) return fail(connection.error());
    cx::ipc::MessageStream stream{std::move(connection).value(), {max_message_bytes, 4}};

    auto incoming = stream.receive();
    if (!incoming) return fail(incoming.error());
    if (!incoming.value() || incoming.value()->kind != cx::ipc::FrameKind::request ||
        incoming.value()->payload.size() > max_message_bytes) {
        std::cerr << "expected one bounded request frame\n";
        return 1;
    }

    cx::ipc::Frame reply;
    reply.kind = cx::ipc::FrameKind::response;
    reply.id = incoming.value()->id;
    reply.format = cx::ipc::PayloadFormat::bytes;
    reply.payload = make_payload("hello from the local IPC server");
    auto sent = stream.send(reply);
    if (!sent) return fail(sent.error());
    stream.close();
    listener.value().close();
    return 0;
}

int run_client(const cx::ipc::Endpoint& endpoint) {
    auto connection = cx::ipc::Connection::connect(endpoint);
    if (!connection) return fail(connection.error());
    cx::ipc::MessageStream stream{std::move(connection).value(), {max_message_bytes, 4}};

    cx::ipc::Frame request;
    request.kind = cx::ipc::FrameKind::request;
    request.id = 1;
    request.format = cx::ipc::PayloadFormat::bytes;
    request.payload = make_payload("hello");
    auto sent = stream.send(request);
    if (!sent) return fail(sent.error());

    auto incoming = stream.receive();
    if (!incoming) return fail(incoming.error());
    if (!incoming.value() || incoming.value()->kind != cx::ipc::FrameKind::response ||
        incoming.value()->id != request.id || incoming.value()->payload.size() > max_message_bytes) {
        std::cerr << "expected a bounded response for request 1\n";
        return 1;
    }
    std::cout << as_text(incoming.value()->payload) << '\n';
    stream.close();
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3 || (std::string_view{argv[1]} != "server" &&
                      std::string_view{argv[1]} != "client")) {
        std::cerr << "usage: cx-ipc-example <server|client> <endpoint>\n";
#ifdef _WIN32
        std::cerr << "endpoint: a logical single-component named-pipe name\n";
#else
        std::cerr << "endpoint: an absolute Unix socket path that does not exist yet\n";
#endif
        return 2;
    }

    auto endpoint = make_endpoint(argv[2]);
    if (!endpoint) return fail(endpoint.error());
    return std::string_view{argv[1]} == "server" ? run_server(endpoint.value())
                                                   : run_client(endpoint.value());
}
