// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "endpoint.hpp"
#include <deque>
#include <span>
#include <vector>

namespace cx::ipc {

enum class FrameKind : std::uint16_t {
    data = 1, request = 2, response = 3, cancel = 4, error = 5, notification = 6
};
enum class PayloadFormat : std::uint32_t { bytes = 0, json = 1, capnp = 2 };
struct Frame {
    FrameKind kind = FrameKind::data;
    PayloadFormat format = PayloadFormat::bytes;
    std::uint64_t id = 0;
    ::cx::Buffer payload;
    [[nodiscard]] Frame clone() const { return {kind,format,id,payload.clone()}; }
};
struct FrameLimits {
    std::size_t max_payload = 16u * 1024u * 1024u;
    std::size_t max_frames_per_push = 1024;
};

// CXIP v1 header (24 bytes, little-endian): magic "CXIP", uint16 version,
// uint16 kind, uint64 correlation id, uint32 payload length, uint32 format.
inline constexpr std::size_t frame_header_bytes = 24;
Result<::cx::Buffer> encode_frame(const Frame&, FrameLimits = {});

// Owns incomplete header/payload bytes across partial reads. Returned frames
// own their payload. A parsing failure remains sticky until reset().
class FrameDecoder {
    FrameLimits limits_;
    std::vector<std::byte> pending_;
    std::optional<Error> failed_;
public:
    explicit FrameDecoder(FrameLimits limits = {}) : limits_(limits) {}
    Result<std::vector<Frame>> push(::cx::Bytes);
    Result<void> finish();
    void reset() noexcept;
    std::size_t pending_bytes() const noexcept { return pending_.size(); }
};

class MessageStream {
    Connection connection_;
    FrameLimits limits_;
    FrameDecoder decoder_;
    std::deque<Frame> ready_;
    bool eof_ = false;
public:
    explicit MessageStream(Connection connection, FrameLimits limits = {})
        : connection_(std::move(connection)), limits_(limits), decoder_(limits) {}
    Result<void> send(const Frame&);
    Result<std::optional<Frame>> receive();
    Result<void> send_for(const Frame&, std::chrono::milliseconds, std::stop_token = {});
    Result<std::optional<Frame>> receive_for(std::chrono::milliseconds, std::stop_token = {});
    bool open() const noexcept { return connection_.open(); }
    Result<Peer> peer() const { return connection_.peer(); }
    void close() noexcept;
};

} // namespace cx::ipc
