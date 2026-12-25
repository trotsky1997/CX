// SPDX-License-Identifier: Apache-2.0
#include "request_state.hpp"

#include <utility>
#include <algorithm>

namespace cx::ipc {
namespace {
bool known_format(PayloadFormat format) noexcept {
    return format == PayloadFormat::bytes || format == PayloadFormat::json ||
           format == PayloadFormat::capnp;
}
} // namespace

std::optional<Frame> RequestState::request(PayloadFormat format, ::cx::Buffer payload) {
    if (closed_ || !known_format(format) || next_id_ == 0 || entries_.size() >= limits_.max_pending ||
        payload.size() > limits_.max_request_bytes) return std::nullopt;

    const auto id = next_id_;
    entries_.emplace(id, Entry{});
    next_id_ = id == std::numeric_limits<std::uint64_t>::max() ? 0 : id + 1;
    ++pending_;
    return Frame{FrameKind::request, format, id, std::move(payload)};
}

std::optional<Frame> RequestState::cancel(std::uint64_t id) {
    if (closed_) return std::nullopt;
    const auto it = entries_.find(id);
    if (it == entries_.end() || it->second.reply) return std::nullopt;
    Frame frame;
    frame.kind = FrameKind::cancel;
    frame.id = id;
    entries_.erase(it);
    --pending_;
    return frame;
}

std::vector<Frame> RequestState::cancel_pending() {
    if (closed_ || pending_ == 0) return {};
    std::vector<Frame> frames;
    // Reserve and construct all output before modifying the correlation state.
    frames.reserve(pending_);
    for (const auto& [id, entry] : entries_) {
        if (!entry.reply) {
            Frame frame;
            frame.kind = FrameKind::cancel;
            frame.id = id;
            frames.push_back(std::move(frame));
        }
    }
    std::sort(frames.begin(), frames.end(), [](const Frame& a, const Frame& b) {
        return a.id < b.id;
    });
    for (const auto& frame : frames) entries_.erase(frame.id);
    pending_ = 0;
    return frames;
}

ReplyStatus RequestState::accept(Frame reply) {
    if (closed_) return ReplyStatus::closed;
    if (reply.kind != FrameKind::response && reply.kind != FrameKind::error)
        return ReplyStatus::invalid_kind;
    if (!known_format(reply.format)) return ReplyStatus::invalid_format;
    const auto it = entries_.find(reply.id);
    if (it == entries_.end()) {
        // Issued IDs are contiguous and never reused, including after take or cancel.
        const bool issued = reply.id != 0 && (next_id_ == 0 || reply.id < next_id_);
        return issued ? ReplyStatus::late : ReplyStatus::unknown_id;
    }
    if (it->second.reply) return ReplyStatus::duplicate;
    const auto bytes = reply.payload.size();
    if (bytes > limits_.max_response_bytes - response_bytes_) return ReplyStatus::byte_limit;
    it->second.reply.emplace(std::move(reply));
    response_bytes_ += bytes;
    --pending_;
    return ReplyStatus::accepted;
}

std::optional<Frame> RequestState::take(std::uint64_t id) {
    const auto it = entries_.find(id);
    if (it == entries_.end() || !it->second.reply) return std::nullopt;
    response_bytes_ -= it->second.reply->payload.size();
    auto reply = std::move(it->second.reply);
    entries_.erase(it);
    return reply;
}

void RequestState::close() noexcept {
    closed_ = true;
    entries_.clear();
    pending_ = 0;
    response_bytes_ = 0;
}

} // namespace cx::ipc
