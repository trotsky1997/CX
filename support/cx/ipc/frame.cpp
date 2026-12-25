// SPDX-License-Identifier: Apache-2.0
#include "frame.hpp"
#include <algorithm>
#include <limits>
#include <new>
#include <stdexcept>

namespace cx::ipc {
namespace {

Error frame_error(ErrorCode code) {
    return {code, "frame", {}};
}

bool known_kind(std::uint64_t value) noexcept {
    return value >= 1 && value <= 6;
}

bool known_format(std::uint64_t value) noexcept {
    return value <= 2;
}

std::uint64_t read_le(::cx::Bytes bytes, std::size_t offset, unsigned count) noexcept {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < count; ++i)
        value |= std::uint64_t(std::to_integer<unsigned>(bytes[offset + i])) << (8 * i);
    return value;
}

void write_le(::cx::MutableBytes bytes, std::size_t offset,
              std::uint64_t value, unsigned count) noexcept {
    for (unsigned i = 0; i < count; ++i)
        bytes[offset + i] = std::byte((value >> (8 * i)) & 0xffu);
}

struct Header {
    FrameKind kind;
    PayloadFormat format;
    std::uint64_t id;
    std::uint32_t length;
};

bool parse_header(::cx::Bytes bytes, Header& header) noexcept {
    if (bytes[0] != std::byte{'C'} || bytes[1] != std::byte{'X'} ||
        bytes[2] != std::byte{'I'} || bytes[3] != std::byte{'P'} ||
        read_le(bytes, 4, 2) != 1)
        return false;
    const auto kind = read_le(bytes, 6, 2);
    const auto format = read_le(bytes, 20, 4);
    if (!known_kind(kind) || !known_format(format))
        return false;
    header = {static_cast<FrameKind>(kind), static_cast<PayloadFormat>(format),
              read_le(bytes, 8, 8), static_cast<std::uint32_t>(read_le(bytes, 16, 4))};
    return true;
}

} // namespace

Result<::cx::Buffer> encode_frame(const Frame& frame, FrameLimits limits) {
    const auto kind = static_cast<std::uint16_t>(frame.kind);
    const auto format = static_cast<std::uint32_t>(frame.format);
    const auto size = frame.payload.size();
    if (!known_kind(kind) || !known_format(format))
        return std::unexpected(frame_error(ErrorCode::invalid_frame));
    if (size > limits.max_payload || size > std::numeric_limits<std::uint32_t>::max() ||
        size > std::numeric_limits<std::size_t>::max() - frame_header_bytes)
        return std::unexpected(frame_error(ErrorCode::limit));
    try {
        auto output = ::cx::Buffer::with_size(frame_header_bytes + size);
        auto bytes = output.bytes();
        bytes[0] = std::byte{'C'};
        bytes[1] = std::byte{'X'};
        bytes[2] = std::byte{'I'};
        bytes[3] = std::byte{'P'};
        write_le(bytes, 4, 1, 2);
        write_le(bytes, 6, kind, 2);
        write_le(bytes, 8, frame.id, 8);
        write_le(bytes, 16, size, 4);
        write_le(bytes, 20, format, 4);
        const auto payload = frame.payload.bytes();
        if (!payload.empty())
            std::copy(payload.begin(), payload.end(), bytes.begin() + frame_header_bytes);
        return output;
    } catch (const std::bad_alloc&) {
        return std::unexpected(frame_error(ErrorCode::system));
    } catch (const std::length_error&) {
        return std::unexpected(frame_error(ErrorCode::limit));
    }
}

Result<std::vector<Frame>> FrameDecoder::push(::cx::Bytes input) {
    if (failed_)
        return std::unexpected(*failed_);
    auto fail = [this](ErrorCode code) -> Result<std::vector<Frame>> {
        failed_ = frame_error(code);
        return std::unexpected(*failed_);
    };
    try {
        std::vector<Frame> frames;
        while (!input.empty() || pending_.size() >= frame_header_bytes) {
            if (pending_.size() < frame_header_bytes) {
                const auto count = std::min(frame_header_bytes - pending_.size(), input.size());
                const auto part = input.first(count);
                pending_.insert(pending_.end(), part.begin(), part.end());
                input = input.subspan(count);
                if (pending_.size() < frame_header_bytes)
                    break;
            }
            Header header{};
            if (!parse_header(pending_, header))
                return fail(ErrorCode::invalid_frame);
            if (header.length > limits_.max_payload ||
                header.length > std::numeric_limits<std::size_t>::max() - frame_header_bytes)
                return fail(ErrorCode::limit);
            const auto total = frame_header_bytes + std::size_t(header.length);
            const auto count = std::min(total - pending_.size(), input.size());
            const auto part = input.first(count);
            pending_.insert(pending_.end(), part.begin(), part.end());
            input = input.subspan(count);
            if (pending_.size() < total)
                break;
            // The limit counts completed frames emitted by this call, not
            // the header of a partially received frame for the next push.
            if (frames.size() >= limits_.max_frames_per_push)
                return fail(ErrorCode::limit);
            Frame frame;
            frame.kind = header.kind;
            frame.format = header.format;
            frame.id = header.id;
            frame.payload = ::cx::Buffer::copy(::cx::Bytes(pending_).subspan(frame_header_bytes));
            frames.push_back(std::move(frame));
            pending_.clear();
        }
        return frames;
    } catch (const std::bad_alloc&) {
        return fail(ErrorCode::system);
    } catch (const std::length_error&) {
        return fail(ErrorCode::limit);
    }
}

Result<void> FrameDecoder::finish() {
    if (failed_)
        return std::unexpected(*failed_);
    if (!pending_.empty()) {
        failed_ = frame_error(ErrorCode::invalid_frame);
        return std::unexpected(*failed_);
    }
    return {};
}

void FrameDecoder::reset() noexcept {
    pending_.clear();
    failed_.reset();
}

} // namespace cx::ipc
