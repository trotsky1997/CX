// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/request_state.hpp>

#include <cassert>
#include <cstdint>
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

int main() {
    out_of_order();
    cancel_and_unknown();
    transport_close();
}
