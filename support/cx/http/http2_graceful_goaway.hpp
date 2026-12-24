// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/http2_frame.hpp>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#endif

namespace cx::http {

// Tracks the stream-admission and drain state for a graceful HTTP/2 shutdown.
// The caller reports accepted and completed streams and sends frames returned
// by take_outbound(). Existing streams remain tracked until completed.
class Http2GracefulGoaway {
public:
    Http2GracefulGoaway() = default;

    // Starts draining. The returned GOAWAY has the highest accepted stream ID
    // as its boundary, so peers may retry streams above that ID. Repeated calls
    // while draining do not queue duplicate frames.
    void begin(std::uint32_t error_code = 0, std::string debug = {});

    // Records a newly accepted client-initiated stream. Returns false when
    // draining has started, or when the ID is invalid or was already recorded.
    bool accept_stream(std::uint32_t stream_id);

    // Marks a tracked stream complete. Returns false if it was not tracked.
    bool complete_stream(std::uint32_t stream_id);

    // Removes queued frames. The initial GOAWAY is queued by begin(); once all
    // tracked streams complete, a final GOAWAY with the same boundary is queued.
    std::vector<Http2Frame> take_outbound();

    bool draining() const noexcept;
    bool complete() const noexcept;
    std::size_t active_streams() const noexcept;
    std::uint32_t last_accepted_stream_id() const noexcept;

private:
    void queue_goaway(std::uint32_t error_code, const std::string& debug);
    void maybe_finish();

    std::vector<std::uint32_t> active_streams_;
    std::vector<Http2Frame> outbound_;
    std::uint32_t last_accepted_stream_id_ = 0;
    std::uint32_t error_code_ = 0;
    std::string debug_;
    bool draining_ = false;
    bool final_goaway_queued_ = false;
};

} // namespace cx::http
