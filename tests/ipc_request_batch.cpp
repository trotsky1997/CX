// SPDX-License-Identifier: Apache-2.0
#include "cx/ipc/request_batch.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;
using namespace cx::ipc;

::cx::Buffer buffer_from(const char* text) {
    return ::cx::Buffer::copy(std::as_bytes(std::span(text, std::strlen(text))));
}

void serve_two(MessageStream stream) {
    auto first = stream.receive_for(2s);
    auto second = stream.receive_for(2s);
    assert(first && first.value());
    assert(second && second.value());
    assert(first.value()->kind == FrameKind::request);
    assert(second.value()->kind == FrameKind::request);

    Frame notification;
    notification.kind = FrameKind::notification;
    notification.format = PayloadFormat::bytes;
    notification.payload = buffer_from("progress");
    assert(stream.send(notification));

    Frame response_b;
    response_b.kind = FrameKind::response;
    response_b.format = PayloadFormat::bytes;
    response_b.id = second.value()->id;
    response_b.payload = buffer_from("second");
    assert(stream.send(response_b));

    Frame response_a;
    response_a.kind = FrameKind::response;
    response_a.format = PayloadFormat::bytes;
    response_a.id = first.value()->id;
    response_a.payload = buffer_from("first");
    assert(stream.send(response_a));
}

void exchange_retains_out_of_order_replies_and_notifications() {
    auto suffix=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
#ifdef _WIN32
    auto endpoint=Endpoint::named_pipe("cx-request-batch-"+suffix);
#else
    auto endpoint=Endpoint::unix_socket((std::filesystem::temp_directory_path()/("cx-batch-"+suffix)).string());
#endif
    assert(endpoint);
    auto listener=Listener::listen(*endpoint); assert(listener);
    auto connection=Connection::connect(*endpoint); assert(connection);
    auto accepted=listener->accept_for(2s); assert(accepted);
    MessageStream server(std::move(*accepted));
    RequestMultiplexer client(std::move(*connection));
    std::thread peer([stream = std::move(server)]() mutable { serve_two(std::move(stream)); });

    std::vector<BatchRequest> requests;
    requests.push_back(BatchRequest{PayloadFormat::bytes, buffer_from("one"), 1s});
    requests.push_back(BatchRequest{PayloadFormat::bytes, buffer_from("two"), 1s});
    std::size_t observed_notifications = 0;
    auto result = RequestBatch::exchange(client, std::move(requests), 2s, {},
        [&](const Frame& frame) {
            assert(frame.kind == FrameKind::notification);
            ++observed_notifications;
        });
    peer.join();

    assert(!result.error);
    assert(!result.stopped);
    assert(!result.timed_out);
    assert(result.replies.size() == 2);
    assert(result.notifications.size() == 1);
    assert(result.unrelated_reply_ids.empty());
    assert(observed_notifications == 1);
    assert(result.find(result.replies[0].id));
    assert(result.find(result.replies[1].id));
    auto first=buffer_from("first"),second=buffer_from("second");
    assert(std::ranges::equal(result.find(result.replies[0].id)->payload.bytes(),first.bytes()));
    assert(std::ranges::equal(result.find(result.replies[1].id)->payload.bytes(),second.bytes()));
}

void exchange_reports_unrelated_replies_without_taking_them() {
    auto suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
#ifdef _WIN32
    auto endpoint = Endpoint::named_pipe("cx-batch-outside-" + suffix);
#else
    auto endpoint = Endpoint::unix_socket((std::filesystem::temp_directory_path() / ("cx-outside-" + suffix)).string());
#endif
    assert(endpoint);
    auto listener = Listener::listen(*endpoint); assert(listener);
    auto connection = Connection::connect(*endpoint); assert(connection);
    auto accepted = listener->accept_for(2s); assert(accepted);
    MessageStream server(std::move(*accepted));
    RequestMultiplexer client(std::move(*connection));

    auto outside_a = client.submit(PayloadFormat::bytes, buffer_from("outside a"), 1s);
    auto outside_b = client.submit(PayloadFormat::bytes, buffer_from("outside b"), 1s);
    assert(outside_a && outside_b);

    std::thread peer([stream = std::move(server)]() mutable {
        auto a = stream.receive_for(2s);
        auto b = stream.receive_for(2s);
        auto batch = stream.receive_for(2s);
        assert(a && a.value() && b && b.value() && batch && batch.value());
        assert(a.value()->kind == FrameKind::request);
        assert(b.value()->kind == FrameKind::request);
        assert(batch.value()->kind == FrameKind::request);

        Frame reply;
        reply.kind = FrameKind::response;
        reply.format = PayloadFormat::bytes;
        reply.id = b.value()->id;
        reply.payload = buffer_from("outside b response");
        assert(stream.send(reply));
        reply.kind = FrameKind::error;
        reply.id = a.value()->id;
        reply.payload = buffer_from("outside a error");
        assert(stream.send(reply));
        reply.kind = FrameKind::response;
        reply.id = batch.value()->id;
        reply.payload = buffer_from("batch response");
        assert(stream.send(reply));
    });

    std::vector<BatchRequest> requests;
    requests.push_back(BatchRequest{PayloadFormat::bytes, buffer_from("batch"), 1s});
    auto result = RequestBatch::exchange(client, std::move(requests), 2s);
    peer.join();

    assert(!result.error && !result.stopped && !result.timed_out);
    assert(result.replies.size() == 1);
    assert(result.unrelated_reply_ids.size() == 2);
    assert(result.unrelated_reply_ids[0] == outside_b.value());
    assert(result.unrelated_reply_ids[1] == outside_a.value());
    assert(!result.find(outside_a.value()) && !result.find(outside_b.value()));
    const auto* batch = result.find(result.replies[0].id);
    auto expected_batch = buffer_from("batch response");
    assert(batch && batch->kind == FrameKind::response);
    assert(std::ranges::equal(batch->payload.bytes(), expected_batch.bytes()));

    auto b = client.take(result.unrelated_reply_ids[0]);
    auto a = client.take(result.unrelated_reply_ids[1]);
    auto expected_b = buffer_from("outside b response");
    auto expected_a = buffer_from("outside a error");
    assert(b && b->kind == FrameKind::response && b->id == outside_b.value());
    assert(a && a->kind == FrameKind::error && a->id == outside_a.value());
    assert(std::ranges::equal(b->payload.bytes(), expected_b.bytes()));
    assert(std::ranges::equal(a->payload.bytes(), expected_a.bytes()));
    assert(!client.take(outside_a.value()) && !client.take(outside_b.value()));
}

} // namespace

int main() {
    exchange_retains_out_of_order_replies_and_notifications();
    exchange_reports_unrelated_replies_without_taking_them();
}
