// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/ipc/request_pipeline_context.hpp"

#include <cassert>
#include <utility>

namespace {
using namespace cx::ipc;
using namespace std::chrono_literals;

// Exercise result ownership and lookup with locally constructed frames.
void test_pipeline_result_lookup() {
    PipelineResult result;
    Frame first;
    first.kind = FrameKind::response;
    first.id = 17;
    Frame second;
    second.kind = FrameKind::error;
    second.id = 21;
    result.replies.push_back({17, std::move(first)});
    result.replies.push_back({19, std::nullopt});
    result.replies.push_back({21, std::move(second)});
    assert(result.find(17) && result.find(17)->kind == FrameKind::response);
    assert(!result.find(19));
    assert(!result.find(20));
    assert(result.find(21) && result.find(21)->kind == FrameKind::error);
    assert(result.complete());
    result.failure = PipelineFailure::deadline;
    assert(!result.complete());
    result.failure = PipelineFailure::none;
    result.cancellation_failed = true;
    assert(!result.complete());
}

// Verify out-of-order correlation against the same state used by the
// multiplexer, using locally constructed response frames.
void test_local_frame_correlation() {
    RequestState state;
    auto first = state.request(PayloadFormat::bytes, {});
    auto second = state.request(PayloadFormat::bytes, {});
    auto third = state.request(PayloadFormat::bytes, {});
    assert(first && second && third);
    assert(state.pending() == 3);

    Frame response;
    response.kind = FrameKind::response;
    response.id = third->id;
    assert(state.accept(response.clone()) == ReplyStatus::accepted);
    assert(state.accept(response.clone()) == ReplyStatus::duplicate);
    response.kind = FrameKind::error;
    response.id = first->id;
    assert(state.accept(response.clone()) == ReplyStatus::accepted);
    assert(state.pending() == 1);
    auto cancel = state.cancel(second->id);
    assert(cancel && cancel->kind == FrameKind::cancel && cancel->id == second->id);
    response.kind = FrameKind::response;
    response.id = second->id;
    assert(state.accept(response.clone()) == ReplyStatus::late);
    auto a = state.take(first->id);
    auto c = state.take(third->id);
    assert(a && a->kind == FrameKind::error);
    assert(c && c->kind == FrameKind::response);
    assert(!state.take(first->id));
    assert(state.pending() == 0);
}

void test_local_invalid_and_unknown_frames() {
    RequestState state;
    Frame frame;
    frame.kind = FrameKind::request;
    frame.id = 1;
    assert(state.accept(frame.clone()) == ReplyStatus::invalid_kind);
    frame.kind = FrameKind::response;
    assert(state.accept(frame.clone()) == ReplyStatus::unknown_id);
    auto request = state.request(PayloadFormat::bytes, {});
    assert(request);
    state.close();
    assert(state.accept(frame.clone()) == ReplyStatus::closed);
}
} // namespace

int main() {
    test_pipeline_result_lookup();
    test_local_frame_correlation();
    test_local_invalid_and_unknown_frames();
}
