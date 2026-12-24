// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/frame.hpp>
#include <cx/ipc/request_state.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>

namespace {

using namespace cx::ipc;

cx::Buffer payload(std::initializer_list<std::byte> bytes) {
    return cx::Buffer(bytes);
}

cx::Bytes bytes_of(const cx::Buffer& buffer) {
    return cx::Bytes{buffer.data(), buffer.size()};
}

bool equal_bytes(cx::Bytes a, cx::Bytes b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
}

Frame sample_frame() {
    Frame frame;
    frame.kind = FrameKind::request;
    frame.format = PayloadFormat::bytes;
    frame.id = UINT64_C(0x0102030405060708);
    frame.payload = payload({std::byte{0x00}, std::byte{0x7f}, std::byte{0xff}});
    return frame;
}

CX_TEST(ipc_frames, wire_layout_and_round_trip) {
    const auto frame = sample_frame();
    auto encoded = encode_frame(frame);
    CX_REQUIRE(encoded);
    const std::array<std::byte, 27> expected{
        std::byte{'C'}, std::byte{'X'}, std::byte{'I'}, std::byte{'P'},
        std::byte{1}, std::byte{0}, std::byte{2}, std::byte{0},
        std::byte{8}, std::byte{7}, std::byte{6}, std::byte{5},
        std::byte{4}, std::byte{3}, std::byte{2}, std::byte{1},
        std::byte{3}, std::byte{0}, std::byte{0}, std::byte{0},
        std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0},
        std::byte{0}, std::byte{0x7f}, std::byte{0xff}
    };
    CX_CHECK(equal_bytes(bytes_of(*encoded), expected));
    FrameDecoder decoder;
    auto frames = decoder.push(bytes_of(*encoded));
    CX_REQUIRE(frames);
    CX_REQUIRE(frames->size() == 1);
    const auto& decoded = frames->front();
    CX_CHECK(decoded.kind == frame.kind);
    CX_CHECK(decoded.format == frame.format);
    CX_CHECK(decoded.id == frame.id);
    CX_CHECK(equal_bytes(bytes_of(decoded.payload), bytes_of(frame.payload)));
    CX_CHECK(decoder.finish());
}

CX_TEST(ipc_frames, fragmented_and_coalesced_stream) {
    auto first = encode_frame(sample_frame());
    CX_REQUIRE(first);
    Frame notification;
    notification.kind = FrameKind::notification;
    notification.format = PayloadFormat::json;
    notification.payload = payload({std::byte{'{'}, std::byte{'}'}});
    auto second = encode_frame(notification);
    CX_REQUIRE(second);
    FrameDecoder decoder;
    const auto wire = bytes_of(*first);
    for (std::size_t i = 0; i + 1 < wire.size(); ++i) {
        auto part = decoder.push(wire.subspan(i, 1));
        CX_REQUIRE(part);
        CX_CHECK(part->empty());
    }
    std::vector<std::byte> tail{wire.back()};
    const auto next = bytes_of(*second);
    tail.insert(tail.end(), next.begin(), next.end());
    auto frames = decoder.push(cx::Bytes{tail.data(), tail.size()});
    CX_REQUIRE(frames);
    CX_REQUIRE(frames->size() == 2);
    CX_CHECK((*frames)[0].id == sample_frame().id);
    CX_CHECK((*frames)[1].kind == FrameKind::notification);
    CX_CHECK((*frames)[1].format == PayloadFormat::json);
    CX_CHECK(equal_bytes(bytes_of((*frames)[1].payload), bytes_of(notification.payload)));
    CX_CHECK(decoder.pending_bytes() == 0);
    CX_CHECK(decoder.finish());
}

CX_TEST(ipc_frames, truncated_stream_and_reset) {
    auto wire = encode_frame(sample_frame());
    CX_REQUIRE(wire);
    for (const std::size_t length : {std::size_t{1}, frame_header_bytes - 1, frame_header_bytes, wire->size() - 1}) {
        FrameDecoder decoder;
        auto part = decoder.push(bytes_of(*wire).first(length));
        CX_REQUIRE(part);
        CX_CHECK(part->empty());
        CX_CHECK(!decoder.finish());
        decoder.reset();
        CX_CHECK(decoder.pending_bytes() == 0);
        auto recovered = decoder.push(bytes_of(*wire));
        CX_REQUIRE(recovered);
        CX_CHECK(recovered->size() == 1);
        CX_CHECK(decoder.finish());
    }
}

CX_TEST(ipc_frames, malformed_headers_are_sticky) {
    auto good = encode_frame(sample_frame());
    CX_REQUIRE(good);
    for (const std::size_t offset : {std::size_t{0}, std::size_t{4}, std::size_t{6}, std::size_t{20}}) {
        auto bad = *good;
        bad.data()[offset] = std::byte{0xff};
        FrameDecoder decoder;
        CX_CHECK(!decoder.push(bytes_of(bad)));
        CX_CHECK(!decoder.push(bytes_of(*good)));
        decoder.reset();
        auto recovered = decoder.push(bytes_of(*good));
        CX_REQUIRE(recovered);
        CX_CHECK(recovered->size() == 1);
    }
}

CX_TEST(ipc_frames, bounded_payload_and_frame_count) {
    auto frame = sample_frame();
    FrameLimits limits;
    limits.max_payload = 2;
    CX_CHECK(!encode_frame(frame, limits));
    auto wire = encode_frame(frame);
    CX_REQUIRE(wire);
    FrameDecoder decoder(limits);
    CX_CHECK(!decoder.push(bytes_of(*wire).first(frame_header_bytes)));
    FrameLimits count_limits;
    count_limits.max_frames_per_push = 1;
    FrameDecoder count_decoder(count_limits);
    const auto one = bytes_of(*wire);
    std::vector<std::byte> twice(one.begin(), one.end());
    twice.insert(twice.end(), one.begin(), one.end());
    CX_CHECK(!count_decoder.push(cx::Bytes{twice.data(), twice.size()}));
}

CX_TEST(ipc_requests, completion_and_ownership) {
    RequestState state;
    auto request = state.request(PayloadFormat::bytes, payload({std::byte{1}}));
    CX_REQUIRE(request);
    CX_CHECK(request->kind == FrameKind::request);
    CX_CHECK(request->id != 0);
    CX_CHECK(state.pending() == 1);
    Frame reply;
    reply.kind = FrameKind::response;
    reply.id = request->id;
    reply.payload = payload({std::byte{42}});
    CX_CHECK(state.accept(reply) == ReplyStatus::accepted);
    CX_CHECK(state.accept(reply) == ReplyStatus::duplicate);
    CX_CHECK(state.pending() == 0);
    CX_CHECK(state.response_bytes() == 1);
    auto taken = state.take(request->id);
    CX_REQUIRE(taken);
    CX_CHECK(taken->kind == FrameKind::response);
    CX_CHECK(equal_bytes(bytes_of(taken->payload), bytes_of(reply.payload)));
    CX_CHECK(!state.take(request->id));
    CX_CHECK(state.response_bytes() == 0);
    CX_CHECK(state.retained() == 0);
}

CX_TEST(ipc_requests, cancellation_and_close) {
    RequestState state;
    auto request = state.request(PayloadFormat::bytes, {});
    CX_REQUIRE(request);
    auto cancel = state.cancel(request->id);
    CX_REQUIRE(cancel);
    CX_CHECK(cancel->kind == FrameKind::cancel);
    CX_CHECK(cancel->id == request->id);
    CX_CHECK(!state.cancel(request->id));
    Frame late;
    late.kind = FrameKind::response;
    late.id = request->id;
    CX_CHECK(state.accept(late) != ReplyStatus::accepted);
    auto next = state.request(PayloadFormat::bytes, {});
    CX_REQUIRE(next);
    CX_CHECK(next->id != request->id);
    state.close();
    CX_CHECK(state.closed());
    CX_CHECK(state.pending() == 0);
    CX_CHECK(state.retained() == 0);
    CX_CHECK(!state.request(PayloadFormat::bytes, {}));
    CX_CHECK(state.accept(late) == ReplyStatus::closed);
}

CX_TEST(ipc_requests, limits_and_invalid_replies) {
    RequestLimits limits;
    limits.max_pending = 1;
    limits.max_request_bytes = 1;
    limits.max_response_bytes = 1;
    RequestState state(limits);
    CX_CHECK(!state.request(PayloadFormat::bytes, payload({std::byte{1}, std::byte{2}})));
    auto request = state.request(PayloadFormat::bytes, payload({std::byte{1}}));
    CX_REQUIRE(request);
    CX_CHECK(!state.request(PayloadFormat::bytes, {}));
    Frame reply;
    reply.kind = FrameKind::notification;
    reply.id = request->id;
    CX_CHECK(state.accept(reply) == ReplyStatus::invalid_kind);
    reply.kind = FrameKind::error;
    reply.id = 0;
    CX_CHECK(state.accept(reply) != ReplyStatus::accepted);
    reply.id = request->id;
    reply.payload = payload({std::byte{1}, std::byte{2}});
    CX_CHECK(state.accept(reply) == ReplyStatus::byte_limit);
    CX_CHECK(state.pending() == 1);
    reply.payload = payload({std::byte{3}});
    CX_CHECK(state.accept(reply) == ReplyStatus::accepted);
    CX_CHECK(!state.request(PayloadFormat::bytes, {}));
    auto taken = state.take(request->id);
    CX_REQUIRE(taken);
    CX_CHECK(taken->kind == FrameKind::error);
    CX_CHECK(state.request(PayloadFormat::bytes, {}).has_value());
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
