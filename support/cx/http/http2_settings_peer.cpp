// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_settings_peer.hpp>

#include <utility>
#include <variant>

namespace cx::http {

Http2SettingsPeer::Http2SettingsPeer(Http2SettingsSender local_sender,
                                     std::size_t max_outstanding)
    : local_sender_(local_sender),
      max_outstanding_(max_outstanding),
      acknowledged_(default_http2_peer_settings()) {}

Http2SettingsResult<Http2Frame>
Http2SettingsPeer::send_settings(const Http2SettingsPayload& settings) {
    // ACK frames do not enter the outstanding SETTINGS queue.
    if (settings.ack || pending_.size() >= max_outstanding_) {
        return Http2SettingsError{Http2SettingsErrorCode::protocol_error, 0};
    }

    auto encoded = encode_http2_settings(settings, local_sender_);
    if (const auto* error = std::get_if<Http2SettingsError>(&encoded)) {
        return *error;
    }

    Http2Frame frame;
    frame.type = 0x4;
    frame.flags = 0;
    frame.stream_id = 0;
    frame.payload = std::move(std::get<std::vector<std::byte>>(encoded));

    // Copy before returning so subsequent caller changes cannot alter the ACK.
    pending_.push_back(settings);
    return frame;
}

Http2SettingsResult<Http2Settings>
Http2SettingsPeer::receive_ack(const Http2Frame& frame) {
    if (frame.type != 0x4 || frame.stream_id != 0 || (frame.flags & 0x1) == 0) {
        return Http2SettingsError{Http2SettingsErrorCode::protocol_error, 0};
    }
    if (!frame.payload.empty()) {
        return Http2SettingsError{Http2SettingsErrorCode::frame_size_error, 0};
    }
    if (pending_.empty()) {
        return Http2SettingsError{Http2SettingsErrorCode::protocol_error, 0};
    }

    auto applied = apply_http2_settings(acknowledged_, pending_.front(), local_sender_);
    if (const auto* error = std::get_if<Http2SettingsError>(&applied)) {
        return *error;
    }

    acknowledged_ = std::get<Http2Settings>(applied);
    pending_.pop_front();
    return acknowledged_;
}

const Http2Settings& Http2SettingsPeer::acknowledged_settings() const noexcept {
    return acknowledged_;
}

std::size_t Http2SettingsPeer::outstanding() const noexcept {
    return pending_.size();
}

std::size_t Http2SettingsPeer::max_outstanding() const noexcept {
    return max_outstanding_;
}

} // namespace cx::http
