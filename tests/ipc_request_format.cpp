// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/request_state.hpp>
#include <cassert>
#include <cstdint>
#include <limits>

using namespace cx::ipc;

int main() {
    RequestState state({1, 2, 2});
    const auto unknown = static_cast<PayloadFormat>(std::numeric_limits<std::uint32_t>::max());
    assert(!state.request(unknown, cx::Buffer::with_size(1)));
    assert(state.pending() == 0 && state.retained() == 0);
    auto request = state.request(PayloadFormat::capnp, {});
    assert(request && request->id == 1);
    Frame invalid{FrameKind::response, unknown, request->id, cx::Buffer::with_size(1)};
    assert(state.accept(std::move(invalid)) == ReplyStatus::invalid_format);
    assert(state.pending() == 1 && state.retained() == 1 && state.response_bytes() == 0);
    assert(!state.take(request->id));

    // Generic correlation permits a valid error frame in a different format.
    Frame error{FrameKind::error, PayloadFormat::bytes, request->id, cx::Buffer::with_size(2)};
    assert(state.accept(std::move(error)) == ReplyStatus::accepted);
    auto owned = state.take(request->id);
    assert(owned && owned->kind == FrameKind::error && owned->payload.size() == 2);
    assert(state.pending() == 0 && state.retained() == 0 && state.response_bytes() == 0);
    assert(!state.request(unknown, {}));
    auto next = state.request(PayloadFormat::json, {});
    assert(next && next->id == 2);
    Frame valid{FrameKind::response, PayloadFormat::json, next->id, {}};
    assert(state.accept(std::move(valid)) == ReplyStatus::accepted);
    assert(state.take(next->id));
    state.close();
    assert(!state.request(PayloadFormat::bytes, {}));
}
