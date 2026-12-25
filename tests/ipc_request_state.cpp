// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/request_state.hpp>

#include <cassert>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

using namespace cx::ipc;

static Frame reply(std::uint64_t id, FrameKind kind = FrameKind::response) {
    Frame frame;
    frame.kind = kind;
    frame.id = id;
    return frame;
}

static void out_of_order() {
    RequestState state({2, 0, 0});
    auto first = state.request(PayloadFormat::json, {});
    auto second = state.request(PayloadFormat::capnp, {});
    assert(first && second);
    assert(first->kind == FrameKind::request && first->format == PayloadFormat::json);
    assert(second->format == PayloadFormat::capnp && second->id > first->id);
    const auto a = first->id;
    const auto b = second->id;
    assert(!state.request(PayloadFormat::bytes, {}));
    assert(state.accept(reply(b, FrameKind::error)) == ReplyStatus::accepted);
    assert(state.pending() == 1 && state.retained() == 2);
    assert(state.accept(reply(b)) == ReplyStatus::duplicate);
    auto result = state.take(b);
    assert(result && result->kind == FrameKind::error && result->id == b);
    assert(state.accept(reply(b)) == ReplyStatus::late);
    assert(state.accept(reply(a)) == ReplyStatus::accepted);
    assert(state.take(a));
    assert(!state.take(a));
    assert(state.pending() == 0 && state.retained() == 0);
}

static void cancel_and_unknown() {
    RequestState state;
    auto request = state.request(PayloadFormat::bytes, {});
    assert(request);
    const auto id = request->id;
    assert(state.accept(reply(id, FrameKind::notification)) == ReplyStatus::invalid_kind);
    assert(state.accept(reply(0)) == ReplyStatus::unknown_id);
    assert(state.accept(reply(id + 1)) == ReplyStatus::unknown_id);
    auto cancel = state.cancel(id);
    assert(cancel && cancel->kind == FrameKind::cancel && cancel->id == id);
    assert(!state.cancel(id));
    assert(state.accept(reply(id)) == ReplyStatus::late);
    auto next = state.request(PayloadFormat::bytes, {});
    assert(next && next->id > id);
}

static void transport_close() {
    RequestState state;
    auto a = state.request(PayloadFormat::bytes, {});
    auto b = state.request(PayloadFormat::bytes, {});
    assert(a && b);
    assert(state.accept(reply(a->id)) == ReplyStatus::accepted);
    state.close();
    state.close();
    assert(state.closed() && state.pending() == 0 && state.retained() == 0);
    assert(state.response_bytes() == 0);
    assert(!state.take(a->id) && !state.cancel(b->id));
    assert(!state.request(PayloadFormat::bytes, {}));
    assert(state.accept(reply(b->id)) == ReplyStatus::closed);
}

static void aggregate_reply_budget() {
    RequestState state({3, 4, 4});
    auto a = state.request(PayloadFormat::bytes, {});
    auto b = state.request(PayloadFormat::bytes, {});
    auto c = state.request(PayloadFormat::bytes, {});
    assert(a && b && c);
    auto first = reply(a->id);
    first.payload = cx::Buffer::with_size(3);
    first.payload.bytes()[0] = std::byte{0x42};
    assert(state.accept(std::move(first)) == ReplyStatus::accepted);
    auto blocked = reply(b->id);
    blocked.payload = cx::Buffer::with_size(2);
    assert(state.accept(blocked.clone()) == ReplyStatus::byte_limit);
    assert(state.pending() == 2 && state.retained() == 3 && state.response_bytes() == 3);
    assert(!state.take(b->id));
    assert(!state.cancel(a->id));
    auto owned = state.take(a->id);
    assert(owned && owned->payload.bytes()[0] == std::byte{0x42});
    assert(state.response_bytes() == 0 && state.retained() == 2);
    assert(state.accept(std::move(blocked)) == ReplyStatus::accepted);
    assert(state.response_bytes() == 2);
    assert(state.cancel(c->id));
    assert(state.accept(reply(c->id)) == ReplyStatus::late);
    assert(state.accept(reply(a->id)) == ReplyStatus::late);
    assert(state.pending() == 0 && state.retained() == 1);
    state.close();
    assert(state.response_bytes() == 0 && state.retained() == 0);
    assert(owned->payload.bytes()[0] == std::byte{0x42});
}

static void cancel_pending_preserves_completed() {
    RequestState state({3, 4, 4});
    auto a = state.request(PayloadFormat::bytes, {});
    auto b = state.request(PayloadFormat::json, {});
    auto c = state.request(PayloadFormat::capnp, {});
    assert(a && b && c);
    auto completed = reply(b->id);
    completed.payload = cx::Buffer::with_size(1);
    completed.payload.bytes()[0] = std::byte{42};
    assert(state.accept(std::move(completed)) == ReplyStatus::accepted);
    auto cancellations = state.cancel_pending();
    assert(cancellations.size() == 2);
    assert(cancellations[0].id == a->id && cancellations[1].id == c->id);
    for (const auto& frame : cancellations)
        assert(frame.kind == FrameKind::cancel && frame.format == PayloadFormat::bytes && frame.payload.empty());
    assert(state.pending() == 0 && state.retained() == 1 && state.response_bytes() == 1);
    assert(state.cancel_pending().empty());
    assert(state.accept(reply(a->id)) == ReplyStatus::late);
    assert(state.accept(reply(c->id)) == ReplyStatus::late);
    assert(state.accept(reply(b->id)) == ReplyStatus::duplicate);
    auto owned = state.take(b->id);
    assert(owned && owned->payload.bytes()[0] == std::byte{42});
    auto next = state.request(PayloadFormat::bytes, {});
    assert(next && next->id > c->id);
    state.close();
    assert(state.cancel_pending().empty());
}

static void request_payload_budget_and_ownership() {
    // Ordinary application payloads: the request limit is per message,
    // while the response budget and retained-entry limit govern replies.
    RequestState state({2, 3, 3});
    auto oversized = cx::Buffer::with_size(4);
    assert(!state.request(PayloadFormat::bytes, std::move(oversized)));
    assert(state.pending() == 0 && state.retained() == 0);
    auto source = cx::Buffer::with_size(3);
    source.bytes()[0] = std::byte{1};
    source.bytes()[1] = std::byte{2};
    source.bytes()[2] = std::byte{3};
    auto request = state.request(PayloadFormat::bytes, source.clone());
    assert(request && request->id == 1 && request->payload.size() == 3);
    source.bytes()[1] = std::byte{9};
    assert(request->payload.bytes()[1] == std::byte{2});
    auto empty = state.request(PayloadFormat::bytes, {});
    assert(empty && empty->id == 2 && empty->payload.empty());
    assert(!state.request(PayloadFormat::bytes, {}));
    // An empty completed reply still owns one retained slot; completing it
    // is not enough to make another request admissible.
    assert(state.accept(reply(empty->id)) == ReplyStatus::accepted);
    assert(state.pending() == 1 && state.retained() == 2 && state.response_bytes() == 0);
    assert(!state.request(PayloadFormat::bytes, {}));
    auto taken = state.take(empty->id);
    assert(taken && taken->payload.empty());
    auto next = state.request(PayloadFormat::bytes, {});
    assert(next && next->id == 3);
    state.close();
    assert(request->payload.bytes()[0] == std::byte{1});
    assert(request->payload.bytes()[1] == std::byte{2});
    assert(request->payload.bytes()[2] == std::byte{3});

    RequestState zero({1,0,0});
    assert(!zero.request(PayloadFormat::bytes,cx::Buffer::with_size(1)));
    auto zero_request = zero.request(PayloadFormat::bytes,{});
    assert(zero_request && zero_request->id == 1);
    assert(zero.accept(reply(zero_request->id)) == ReplyStatus::accepted);
    assert(zero.response_bytes() == 0 && zero.retained() == 1);
    auto zero_reply = zero.take(zero_request->id);
    assert(zero_reply && zero_reply->payload.empty() && zero.retained() == 0);
}

static cx::Buffer application_text(std::string_view value) {
    return cx::Buffer::copy(std::as_bytes(std::span(value.data(),value.size())));
}
static void frame_correlation_roundtrip() {
    // This is a pure in-memory exchange using only valid application frames.
    const auto roundtrip = [](const Frame& original) -> Frame {
        auto encoded = encode_frame(original);
        assert(encoded);
        FrameDecoder decoder;
        const auto bytes = encoded->bytes();
        const auto first = bytes.size()/2;
        auto partial = decoder.push(bytes.first(first));
        assert(partial && partial->empty());
        auto complete = decoder.push(bytes.subspan(first));
        assert(complete && complete->size() == 1 && decoder.finish());
        return std::move(complete->front());
    };
    RequestState state;
    auto alpha = state.request(PayloadFormat::bytes, application_text("calculate"));
    auto beta = state.request(PayloadFormat::json, application_text(R"({"query":"status"})"));
    assert(alpha && beta);
    const auto server_a = roundtrip(*alpha);
    const auto server_b = roundtrip(*beta);
    assert(server_a.kind == FrameKind::request && server_a.id == alpha->id);
    assert(server_b.kind == FrameKind::request && server_b.id == beta->id);
    assert(server_b.format == PayloadFormat::json);
    auto reconstruct = [](cx::Bytes bytes) {
        return std::string(reinterpret_cast<const char*>(bytes.data()),bytes.size());
    };
    assert(reconstruct(server_a.payload.bytes()) == "calculate");
    assert(reconstruct(server_b.payload.bytes()) == R"({"query":"status"})");

    // The application responds to the second request first, then publishes
    // a valid standalone notification and the first request's error reply.
    auto response = roundtrip(Frame{FrameKind::response,server_b.format,server_b.id,
                                    application_text(R"({"status":"ready"})")});
    assert(state.accept(std::move(response)) == ReplyStatus::accepted);
    auto notice = roundtrip(Frame{FrameKind::notification,PayloadFormat::bytes,0,
                                  application_text("working")});
    assert(notice.kind == FrameKind::notification && notice.id == 0);
    assert(reconstruct(notice.payload.bytes()) == "working");
    assert(state.pending() == 1 && state.retained() == 2);
    auto error = roundtrip(Frame{FrameKind::error,server_a.format,server_a.id,
                                 application_text("not available")});
    assert(state.accept(std::move(error)) == ReplyStatus::accepted);
    assert(state.pending() == 0 && state.retained() == 2);
    auto owned_a = state.take(alpha->id);
    auto owned_b = state.take(beta->id);
    assert(owned_a && owned_b && owned_a->kind == FrameKind::error && owned_b->kind == FrameKind::response);
    assert(owned_a->format == PayloadFormat::bytes && owned_b->format == PayloadFormat::json);
    assert(reconstruct(owned_a->payload.bytes()) == "not available");
    assert(reconstruct(owned_b->payload.bytes()) == R"({"status":"ready"})");
    auto gamma = state.request(PayloadFormat::bytes, application_text("later"));
    assert(gamma);
    auto cancellation = state.cancel(gamma->id);
    assert(cancellation);
    auto server_cancel = roundtrip(*cancellation);
    assert(server_cancel.kind == FrameKind::cancel && server_cancel.id == gamma->id && server_cancel.payload.empty());
    assert(state.pending() == 0 && state.retained() == 0);
    state.close();
    assert(reconstruct(owned_b->payload.bytes()) == R"({"status":"ready"})");
}

int main() {
    frame_correlation_roundtrip();
    request_payload_budget_and_ownership();
    cancel_pending_preserves_completed();
    aggregate_reply_budget();
    out_of_order();
    cancel_and_unknown();
    transport_close();
}
