// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/request_client.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <thread>
#include <utility>

namespace cx::ipc::test {
namespace {

::cx::Buffer bytes(const char* text) {
    ::cx::Buffer result;
    for (const char* p = text; *p; ++p) result.push_back(static_cast<std::byte>(*p));
    return result;
}

} // namespace

// Integration test helper. The test runner supplies a unique local socket
// endpoint path and runs this only on platforms with Unix domain sockets.
void request_client_local_round_trip(const Endpoint& endpoint) {
    auto listener_result = Listener::listen(endpoint);
    assert(listener_result);
    Listener listener = std::move(*listener_result);

    std::thread server([&listener] {
        auto accepted = listener.accept();
        assert(accepted);
        MessageStream stream(std::move(*accepted));
        auto incoming = stream.receive_for(std::chrono::seconds(2));
        assert(incoming && *incoming);
        Frame request = std::move(**incoming);
        assert(request.kind == FrameKind::request);

        // Return a second response first to exercise out-of-order correlation.
        auto second = stream.receive_for(std::chrono::seconds(2));
        assert(second && *second);
        Frame request2 = std::move(**second);
        assert(request2.kind == FrameKind::request);
        assert(stream.send_for(Frame{FrameKind::response, PayloadFormat::bytes,
                                     request2.id, bytes("two")}, std::chrono::seconds(2)));
        assert(stream.send_for(Frame{FrameKind::response, PayloadFormat::bytes,
                                     request.id, bytes("one")}, std::chrono::seconds(2)));
        stream.close();
    });

    auto connection = Connection::connect(endpoint, ConnectOptions{std::chrono::seconds(2)});
    assert(connection);
    RequestClient client(std::move(*connection));
    auto first = client.submit(PayloadFormat::bytes, bytes("first"), std::chrono::seconds(2));
    auto second = client.submit(PayloadFormat::bytes, bytes("second"), std::chrono::seconds(2));
    assert(first && second);

    auto event1 = client.pump(std::chrono::seconds(2));
    auto event2 = client.pump(std::chrono::seconds(2));
    assert(event1 && *event1 && event2 && *event2);
    auto reply1 = client.take(*first);
    auto reply2 = client.take(*second);
    assert(reply1 && reply2);
    assert(reply1->id == *first && reply1->kind == FrameKind::response);
    assert(reply2->id == *second && reply2->kind == FrameKind::response);
    assert(reply1->payload == bytes("one"));
    assert(reply2->payload == bytes("two"));
    server.join();
}

// Exercises state-backed cancellation, owning take, and notification delivery
// through the public client API; endpoint is explicitly supplied by the caller.
void request_client_cancel_and_notification(const Endpoint& endpoint) {
    auto listener_result = Listener::listen(endpoint);
    assert(listener_result);
    Listener listener = std::move(*listener_result);

    std::thread server([&listener] {
        auto accepted = listener.accept();
        assert(accepted);
        MessageStream stream(std::move(*accepted));
        auto request = stream.receive_for(std::chrono::seconds(2));
        assert(request && *request);
        auto cancellation = stream.receive_for(std::chrono::seconds(2));
        assert(cancellation && *cancellation);
        assert((**cancellation).kind == FrameKind::cancel);
        assert(stream.send_for(Frame{FrameKind::notification, PayloadFormat::bytes,
                                     0, bytes("notice")}, std::chrono::seconds(2)));
        stream.close();
    });

    auto connection = Connection::connect(endpoint, ConnectOptions{std::chrono::seconds(2)});
    assert(connection);
    RequestClient client(std::move(*connection));
    auto id = client.submit(PayloadFormat::bytes, bytes("work"), std::chrono::seconds(2));
    assert(id);
    assert(client.cancel(*id, std::chrono::seconds(2)));
    auto event = client.pump(std::chrono::seconds(2));
    assert(event && *event);
    assert((**event).kind == RequestClient::Event::Kind::notification);
    assert((**event).frame.payload == bytes("notice"));
    server.join();
}

} // namespace cx::ipc::test
