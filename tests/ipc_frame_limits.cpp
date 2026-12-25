// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/frame.hpp>
#include <cassert>
#include <algorithm>
#include <vector>

namespace {
using namespace cx::ipc;
void split_ownership() {
    const std::vector<std::byte> original{std::byte{0}, std::byte{0xff}, std::byte{0x33}};
    Frame frame;
    frame.id = 17;
    frame.payload = cx::Buffer::copy(original);
    auto wire = encode_frame(frame);
    assert(wire);
    for (std::size_t split = 0; split <= wire->size(); ++split) {
        FrameDecoder decoder(FrameLimits{original.size(), 1});
        auto left = cx::Buffer::copy(wire->bytes().first(split));
        auto right = cx::Buffer::copy(wire->bytes().subspan(split));
        auto first = decoder.push(left.bytes());
        assert(first && first->size() == (split == wire->size() ? 1 : 0));
        // The decoder must own incomplete input and not borrow caller storage.
        std::fill(left.bytes().begin(), left.bytes().end(), std::byte{0xa5});
        left.clear();
        auto second = decoder.push(right.bytes());
        assert(second && first->size() + second->size() == 1);
        std::fill(right.bytes().begin(), right.bytes().end(), std::byte{0x55});
        right.clear();
        assert(decoder.finish());
        decoder.reset();
        const auto& decoded = first->empty() ? second->front() : first->front();
        assert(decoded.id == 17);
        assert(std::equal(decoded.payload.bytes().begin(), decoded.payload.bytes().end(),
                          original.begin(), original.end()));
    }

    Frame empty;
    auto encoded = encode_frame(empty, FrameLimits{0, 1});
    assert(encoded && encoded->size() == frame_header_bytes);
    FrameDecoder zero(FrameLimits{0, 1});
    auto decoded = zero.push(encoded->bytes());
    assert(decoded && decoded->size() == 1 && decoded->front().payload.empty());
    assert(zero.finish());
}
} // namespace

int main() {
    split_ownership();
    using namespace cx::ipc;
    Frame frame;
    frame.id = 42;
    frame.payload = cx::Buffer::copy(cx::Bytes{});
    std::vector<std::byte> payload{std::byte{1},std::byte{2},std::byte{3}};
    frame.payload = cx::Buffer::copy(payload);
    auto encoded = encode_frame(frame);
    assert(encoded);
    auto bytes = encoded->bytes();
    FrameLimits limits{};
    limits.max_frames_per_push=1;
    FrameDecoder decoder(limits);
    // The second frame is deliberately still incomplete.
    std::vector<std::byte> first(bytes.begin(),bytes.end());
    const auto partial = bytes.first(frame_header_bytes+1);
    first.insert(first.end(),partial.begin(),partial.end());
    auto result = decoder.push(first);
    assert(result && result->size()==1 && result->front().id==42);
    assert(decoder.pending_bytes()==partial.size());
    auto next = decoder.push(bytes.subspan(partial.size()));
    assert(next && next->size()==1 && next->front().payload.size()==3);
    assert(decoder.finish());
    decoder.reset();
    std::vector<std::byte> two(bytes.begin(),bytes.end());
    two.insert(two.end(),bytes.begin(),bytes.end());
    auto over = decoder.push(two);
    assert(!over && over.error().code==ErrorCode::limit);
    assert(!decoder.finish());
}
