// SPDX-License-Identifier: Apache-2.0
// Source-only decoder stream unit: exercises fragmented input, ordered owning
// frames, clean EOF, and truncated EOF without requiring a native endpoint.
#include <cx/ipc/frame.hpp>

#include <cassert>
#include <cstddef>
#include <vector>

namespace {
using namespace cx::ipc;

Frame make_frame(std::uint64_t id, std::byte value) {
    Frame frame;
    frame.kind = FrameKind::data;
    frame.id = id;
    frame.payload = ::cx::Buffer::copy(::cx::Bytes(&value, 1));
    return frame;
}

void fragmented_order_and_clean_eof() {
    const auto first = encode_frame(make_frame(11, std::byte{0x31}));
    const auto second = encode_frame(make_frame(12, std::byte{0x32}));
    assert(first && second);

    std::vector<std::byte> stream;
    stream.insert(stream.end(), first->bytes().begin(), first->bytes().end());
    stream.insert(stream.end(), second->bytes().begin(), second->bytes().end());

    FrameDecoder decoder;
    std::vector<Frame> received;
    for (std::size_t offset = 0; offset < stream.size();) {
        const auto count = (offset % 5) + 1;
        const auto length = count < stream.size() - offset ? count : stream.size() - offset;
        auto decoded = decoder.push(::cx::Bytes(stream).subspan(offset, length));
        assert(decoded);
        for (auto& frame : *decoded) received.push_back(std::move(frame));
        offset += length;
    }
    assert(decoder.finish());
    assert(received.size() == 2);
    assert(received[0].id == 11 && received[0].payload.bytes()[0] == std::byte{0x31});
    assert(received[1].id == 12 && received[1].payload.bytes()[0] == std::byte{0x32});
}

void truncated_eof_is_an_error() {
    auto encoded = encode_frame(make_frame(21, std::byte{0x41}));
    assert(encoded && encoded->size() > 1);
    FrameDecoder decoder;
    auto partial = decoder.push(encoded->bytes().first(encoded->size() - 1));
    assert(partial && partial->empty());
    assert(!decoder.finish());
}
} // namespace

int main() {
    fragmented_order_and_clean_eof();
    truncated_eof_is_an_error();
}
