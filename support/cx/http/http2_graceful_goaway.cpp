// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_graceful_goaway.hpp>

#include <algorithm>
#include <limits>
#include <utility>

namespace cx::http {
namespace {
constexpr std::uint8_t goaway_type = 0x7;
constexpr std::uint32_t max_stream_id = 0x7fffffffu;

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
    out.push_back(static_cast<std::byte>((value >> 24) & 0xffu));
    out.push_back(static_cast<std::byte>((value >> 16) & 0xffu));
    out.push_back(static_cast<std::byte>((value >> 8) & 0xffu));
    out.push_back(static_cast<std::byte>(value & 0xffu));
}
}

void Http2GracefulGoaway::begin(std::uint32_t error_code, std::string debug) {
    if (draining_) return;
    draining_ = true;
    error_code_ = error_code;
    if(debug.size()>16376)debug.resize(16376);
    debug_ = std::move(debug);
    queue_goaway(error_code_, debug_);
    if(active_streams_.empty())final_goaway_queued_=true;
}

bool Http2GracefulGoaway::accept_stream(std::uint32_t stream_id) {
    if (draining_ || stream_id == 0 || !(stream_id&1) || stream_id > max_stream_id ||
        stream_id <= last_accepted_stream_id_ ||
        std::find(active_streams_.begin(), active_streams_.end(), stream_id) != active_streams_.end()) {
        return false;
    }
    active_streams_.push_back(stream_id);
    last_accepted_stream_id_ = stream_id;
    return true;
}

bool Http2GracefulGoaway::complete_stream(std::uint32_t stream_id) {
    const auto it = std::find(active_streams_.begin(), active_streams_.end(), stream_id);
    if (it == active_streams_.end()) return false;
    active_streams_.erase(it);
    maybe_finish();
    return true;
}

std::vector<Http2Frame> Http2GracefulGoaway::take_outbound() {
    std::vector<Http2Frame> result;
    result.swap(outbound_);
    return result;
}

bool Http2GracefulGoaway::draining() const noexcept { return draining_; }
bool Http2GracefulGoaway::complete() const noexcept { return draining_ && final_goaway_queued_; }
std::size_t Http2GracefulGoaway::active_streams() const noexcept { return active_streams_.size(); }
std::uint32_t Http2GracefulGoaway::last_accepted_stream_id() const noexcept { return last_accepted_stream_id_; }

void Http2GracefulGoaway::queue_goaway(std::uint32_t error_code, const std::string& debug) {
    Http2Frame frame;
    frame.type = goaway_type;
    frame.stream_id = 0;
    frame.payload.reserve(8 + debug.size());
    append_u32(frame.payload, last_accepted_stream_id_ & max_stream_id);
    append_u32(frame.payload, error_code);
    for (const unsigned char ch : debug) frame.payload.push_back(static_cast<std::byte>(ch));
    outbound_.push_back(std::move(frame));
}

void Http2GracefulGoaway::maybe_finish() {
    if (!draining_ || final_goaway_queued_ || !active_streams_.empty()) return;
    // RFC 7540 permits the final boundary to be equal to or lower than the
    // first boundary. Repeating the same boundary preserves accepted streams.
    queue_goaway(error_code_, debug_);
    final_goaway_queued_ = true;
}

} // namespace cx::http
