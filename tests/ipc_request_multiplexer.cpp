// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/request_multiplexer.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>
#include <cstddef>
#include <stop_token>
#include <utility>

// Source-level integration tests for a local socket pair supplied by the
// project's IPC test fixture. Keep the fixture declaration in this test so
// the intended contract is explicit.
#include <cx/ipc/endpoint.hpp>

namespace {
using namespace cx::ipc;
using namespace std::chrono_literals;

// The repository's endpoint API creates named local endpoints, so these tests
// use a unique test endpoint and two real MessageStreams over its connection.
void request_multiplexer_round_trip(const Endpoint& endpoint) {
    auto listener_result = Listener::listen(endpoint);
    assert(listener_result);
    auto listener = std::move(*listener_result);
    auto client_connection_result = Connection::connect(endpoint);
    assert(client_connection_result);
    auto server_connection_result = listener.accept_for(2s);
    assert(server_connection_result);

    RequestMultiplexer client(std::move(*client_connection_result));
    MessageStream server(std::move(*server_connection_result));

    auto make_payload = [](char value) {
        auto payload = ::cx::Buffer::with_size(1);
        payload.bytes()[0] = static_cast<std::byte>(value);
        return payload;
    };
    auto first = client.submit(PayloadFormat::bytes, make_payload('a'), 2s);
    auto second = client.submit(PayloadFormat::bytes, make_payload('b'), 2s);
    assert(first && second && *first != *second);

    auto incoming_a = server.receive_for(2s);
    auto incoming_b = server.receive_for(2s);
    assert(incoming_a && *incoming_a && incoming_b && *incoming_b);
    assert((**incoming_a).kind == FrameKind::request);
    assert((**incoming_b).kind == FrameKind::request);

    Frame reply_b{FrameKind::response, PayloadFormat::bytes, (**incoming_b).id, make_payload('B')};
    Frame reply_a{FrameKind::response, PayloadFormat::bytes, (**incoming_a).id, make_payload('A')};
    assert(server.send_for(reply_b, 2s));
    assert(server.send_for(reply_a, 2s));

    auto event_b = client.pump(2s);
    auto event_a = client.pump(2s);
    assert(event_b && *event_b && (**event_b).id == *second);
    assert(event_a && *event_a && (**event_a).id == *first);
    auto result_a = client.take(*first);
    auto result_b = client.take(*second);
    assert(result_a && result_b);
    assert(result_a->id == *first && result_b->id == *second);
    assert(result_a->payload.size() == 1 && result_a->payload.bytes()[0] == std::byte('A'));
    assert(result_b->payload.size() == 1 && result_b->payload.bytes()[0] == std::byte('B'));
    assert(client.retained() == 0);
}

void cancellation_and_close(const Endpoint& endpoint) {
    auto listener_result = Listener::listen(endpoint);
    assert(listener_result);
    auto listener = std::move(*listener_result);
    auto connection_result = Connection::connect(endpoint);
    assert(connection_result);
    auto peer_result = listener.accept_for(2s);
    assert(peer_result);

    RequestMultiplexer client(std::move(*connection_result));
    MessageStream peer(std::move(*peer_result));
    ::cx::Buffer payload;
    auto id = client.submit(PayloadFormat::bytes, std::move(payload), 2s);
    assert(id);
    auto request = peer.receive_for(2s);
    assert(request && *request);
    assert(client.cancel(*id, 2s));
    auto cancellation = peer.receive_for(2s);
    assert(cancellation && *cancellation);
    assert((**cancellation).kind == FrameKind::cancel);
    assert((**cancellation).id == *id);
    assert(!client.take(*id));

    client.close();
    assert(!client.open());
    auto closed = client.pump(1ms);
    assert(!closed && closed.error().code == ErrorCode::closed);
}

void bounded_capacity(const Endpoint& endpoint) {
    auto listener_result = Listener::listen(endpoint);
    assert(listener_result);
    auto listener = std::move(*listener_result);
    auto connection_result = Connection::connect(endpoint);
    assert(connection_result);
    auto peer_result = listener.accept_for(2s);
    assert(peer_result);

    RequestLimits limits;
    limits.max_pending = 1;
    RequestMultiplexer client(std::move(*connection_result), limits);
    ::cx::Buffer payload;
    assert(client.submit(PayloadFormat::bytes, payload.clone(), 2s));
    auto rejected = client.submit(PayloadFormat::bytes, payload.clone(), 2s);
    assert(!rejected && rejected.error().code == ErrorCode::limit);
}

} // namespace

int main() {
    const auto suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
#ifdef _WIN32
    auto endpoint = Endpoint::named_pipe("cx-multiplexer-" + suffix);
#else
    auto endpoint = Endpoint::unix_socket((std::filesystem::temp_directory_path() / ("cx-mux-" + suffix)).string());
#endif
    assert(endpoint);
    request_multiplexer_round_trip(*endpoint);
    cancellation_and_close(*endpoint);
    bounded_capacity(*endpoint);
}
