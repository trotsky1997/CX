// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/http2_settings.hpp>
#include <cstddef>
#include <deque>
#endif

namespace cx::http {

// Tracks locally sent SETTINGS until the peer acknowledges them in wire order.
// The connection owns transport scheduling and stream window adjustments.
class Http2SettingsPeer {
public:
    explicit Http2SettingsPeer(Http2SettingsSender local_sender,
                               std::size_t max_outstanding = 16);

    // Creates a SETTINGS frame and records an owned copy of its entries.
    // Call when committing the frame to the connection's outbound queue.
    // A failure leaves the pending queue unchanged.
    Http2SettingsResult<Http2Frame> send_settings(const Http2SettingsPayload&);

    // Processes a received SETTINGS ACK. On success returns the newly
    // acknowledged local settings. Invalid frames leave all state unchanged.
    Http2SettingsResult<Http2Settings> receive_ack(const Http2Frame&);

    const Http2Settings& acknowledged_settings() const noexcept;
    std::size_t outstanding() const noexcept;
    std::size_t max_outstanding() const noexcept;

private:
    Http2SettingsSender local_sender_;
    std::size_t max_outstanding_;
    Http2Settings acknowledged_;
    std::deque<Http2SettingsPayload> pending_;
};

} // namespace cx::http
