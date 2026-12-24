// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/frame.hpp>

#include <array>
#include <cassert>
#include <chrono>
#include <string_view>
#include <thread>
#include <utility>

using namespace std::chrono_literals;
using namespace cx::ipc;

namespace {

Endpoint local_endpoint() {
#if defined(_WIN32)
    auto endpoint = Endpoint::named_pipe("cx-ipc-message-deadline-test");
#else
    auto endpoint = Endpoint::unix_socket("/tmp/cx-ipc-message-deadline-test.sock");
#endif
    assert(endpoint);
    return std::move(*endpoint);
}

Frame frame_with(std::string_view text, std::uint64_t id) {
    Frame frame;
    frame.kind = FrameKind::data;
    frame.id = id;
    frame.payload = ::cx::Buffer::copy(::cx::Bytes(
        reinterpret_cast<const std::byte*>(text.data()), text.size()));
    return frame;
}

void fragmented_receive_timeout_then_retry() {
    auto listener_result = Listener::listen(local_endpoint());
    assert(listener_result);
    auto listener = std::move(*listener_result);

    Result<Connection> accepted = std::unexpected(
        Error{ErrorCode::system, "test", "accept not completed"});
    std::jthread acceptor([&] { accepted = listener.accept(); });
    auto client_result = Connection::connect(local_endpoint());
    assert(client_result);
    auto client = std::move(*client_result);
    acceptor.join();
    assert(accepted);
    MessageStream receiver(std::move(*accepted));

    const auto encoded = encode_frame(frame_with("fragmented payload", 17));
    assert(encoded);
    const auto wire = encoded->bytes();
    const auto split = wire.size() / 2;
    auto first = client.write_some(wire.first(split));
    assert(first && *first == split);

    auto timed_out = receiver.receive_for(20ms);
    assert(!timed_out && timed_out.error().code == ErrorCode::timeout);

    auto second = client.write_some(wire.subspan(split));
    assert(second && *second == wire.size() - split);
    auto received = receiver.receive_for(1s);
    assert(received && *received && (*received)->id == 17);
    assert((*received)->payload.size() == std::string_view("fragmented payload").size());

    receiver.close();
    client.close();
    listener.close();
}

void deadline_send_uses_local_peer() {
    auto listener_result = Listener::listen(local_endpoint());
    assert(listener_result);
    auto listener = std::move(*listener_result);

    Result<Connection> accepted = std::unexpected(
        Error{ErrorCode::system, "test", "accept not completed"});
    std::jthread acceptor([&] { accepted = listener.accept(); });
    auto client_result = Connection::connect(local_endpoint());
    assert(client_result);
    auto client = std::move(*client_result);
    acceptor.join();
    assert(accepted);

    MessageStream sender(std::move(client));
    MessageStream receiver(std::move(*accepted));
    auto sent = sender.send_for(frame_with("deadline send", 23), 1s);
    assert(sent);
    auto received = receiver.receive_for(1s);
    assert(received && *received && (*received)->id == 23);

    sender.close();
    receiver.close();
    listener.close();
}

} // namespace

int main() {
    fragmented_receive_timeout_then_retry();
    deadline_send_uses_local_peer();
}
