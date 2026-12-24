// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/frame.hpp>
#include <array>
#include <cstdlib>
#include <limits>
#include <vector>

namespace {
using namespace cx::ipc;

void require(bool condition) {
    if (!condition)
        std::abort();
}

constexpr std::array<std::byte, 27> fixture{
    std::byte{'C'}, std::byte{'X'}, std::byte{'I'}, std::byte{'P'},
    std::byte{1}, std::byte{0}, std::byte{2}, std::byte{0},
    std::byte{8}, std::byte{7}, std::byte{6}, std::byte{5},
    std::byte{4}, std::byte{3}, std::byte{2}, std::byte{1},
    std::byte{3}, std::byte{0}, std::byte{0}, std::byte{0},
    std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0},
    std::byte{'a'}, std::byte{'b'}, std::byte{'c'}
};

Frame sample() {
    Frame frame;
    frame.kind = FrameKind::request;
    frame.format = PayloadFormat::json;
    frame.id = 0x0102030405060708ULL;
    frame.payload = ::cx::Buffer::copy(::cx::Bytes(fixture).subspan(frame_header_bytes));
    return frame;
}

void check_sample(const Frame& frame) {
    require(frame.kind == FrameKind::request && frame.format == PayloadFormat::json);
    require(frame.id == 0x0102030405060708ULL && frame.payload.size() == 3);
    const auto bytes = frame.payload.bytes();
    require(bytes[0] == std::byte{'a'} && bytes[1] == std::byte{'b'} && bytes[2] == std::byte{'c'});
}

void layout() {
    auto encoded = encode_frame(sample());
    require(bool(encoded));
    const auto bytes = encoded.value().bytes();
    require(bytes.size() == fixture.size());
    for (std::size_t i = 0; i < bytes.size(); ++i)
        require(bytes[i] == fixture[i]);
}

void fragments() {
    FrameDecoder decoder;
    const ::cx::Bytes bytes(fixture);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        auto result = decoder.push(bytes.subspan(i, 1));
        require(bool(result));
        if (i + 1 == bytes.size()) {
            require(result.value().size() == 1);
            check_sample(result.value()[0]);
        } else {
            require(result.value().empty());
            require(decoder.pending_bytes() == i + 1);
        }
    }
    require(decoder.pending_bytes() == 0 && bool(decoder.finish()));
}

void coalesced() {
    Frame empty;
    empty.kind = FrameKind::notification;
    auto encoded = encode_frame(empty);
    require(bool(encoded) && encoded.value().size() == frame_header_bytes);
    std::vector<std::byte> input(fixture.begin(), fixture.end());
    const auto bytes = encoded.value().bytes();
    input.insert(input.end(), bytes.begin(), bytes.end());
    input.insert(input.end(), fixture.begin(), fixture.end());
    FrameDecoder decoder;
    auto first = decoder.push(::cx::Bytes(input).first(5));
    require(bool(first) && first.value().empty());
    auto rest = decoder.push(::cx::Bytes(input).subspan(5));
    require(bool(rest) && rest.value().size() == 3);
    check_sample(rest.value()[0]);
    require(rest.value()[1].kind == FrameKind::notification && rest.value()[1].payload.empty());
    check_sample(rest.value()[2]);
    require(bool(decoder.finish()));
}

void malformed() {
    for (const auto offset : {0u, 4u, 6u, 20u}) {
        auto bytes = fixture;
        bytes[offset] = std::byte{0xff};
        FrameDecoder decoder;
        auto result = decoder.push(bytes);
        require(!result && result.error().code == ErrorCode::invalid_frame);
        require(!decoder.push(fixture) && !decoder.finish());
        decoder.reset();
        require(decoder.pending_bytes() == 0);
        auto recovered = decoder.push(fixture);
        require(bool(recovered) && recovered.value().size() == 1);
    }
    for (const auto count : {std::size_t(1), frame_header_bytes, fixture.size() - 1}) {
        FrameDecoder decoder;
        auto result = decoder.push(::cx::Bytes(fixture).first(count));
        require(bool(result) && result.value().empty());
        auto end = decoder.finish();
        require(!end && end.error().code == ErrorCode::invalid_frame);
        require(!decoder.push(fixture));
        decoder.reset();
        require(bool(decoder.finish()));
    }
    auto frame = sample();
    frame.kind = static_cast<FrameKind>(0);
    require(!encode_frame(frame));
    frame.kind = FrameKind::data;
    frame.format = static_cast<PayloadFormat>(3);
    require(!encode_frame(frame));
}

void limits() {
    FrameLimits small{2, 1};
    auto encoded = encode_frame(sample(), small);
    require(!encoded && encoded.error().code == ErrorCode::limit);
    FrameDecoder decoder(small);
    auto oversized = decoder.push(::cx::Bytes(fixture).first(frame_header_bytes));
    require(!oversized && oversized.error().code == ErrorCode::limit);
    require(!decoder.finish());
    decoder.reset();
    Frame empty;
    auto wire = encode_frame(empty);
    require(bool(wire));
    const auto bytes = wire.value().bytes();
    std::vector<std::byte> twice(bytes.begin(), bytes.end());
    twice.insert(twice.end(), bytes.begin(), bytes.end());
    auto excess = decoder.push(twice);
    require(!excess && excess.error().code == ErrorCode::limit);
    require(!decoder.push(bytes));
    decoder.reset();
    auto one = decoder.push(bytes);
    require(bool(one) && one.value().size() == 1);
    FrameDecoder none(FrameLimits{0, 0});
    auto denied = none.push(bytes);
    require(!denied && denied.error().code == ErrorCode::limit);
    auto huge = fixture;
    for (std::size_t i = 16; i < 20; ++i)
        huge[i] = std::byte{0xff};
    FrameDecoder bounded;
    auto rejected = bounded.push(huge);
    require(!rejected && rejected.error().code == ErrorCode::limit);
}
} // namespace

int main() {
    layout();
    fragments();
    coalesced();
    malformed();
    limits();
}
