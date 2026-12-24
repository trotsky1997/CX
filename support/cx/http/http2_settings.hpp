// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/http2_connection.hpp>
#include <cstddef>
#include <cstdint>
#include <span>
#include <variant>
#include <vector>
#endif

namespace cx::http {

struct Http2Settings;

enum class Http2SettingsId : std::uint16_t {
    header_table_size = 0x1,
    enable_push = 0x2,
    max_concurrent_streams = 0x3,
    initial_window_size = 0x4,
    max_frame_size = 0x5,
    max_header_list_size = 0x6
};

// The sender determines whether ENABLE_PUSH is permitted (RFC 7540).
enum class Http2SettingsSender { client, server };

enum class Http2SettingsErrorCode : std::uint32_t {
    protocol_error = 0x1,
    flow_control_error = 0x3,
    frame_size_error = 0x6
};

struct Http2SettingsError {
    Http2SettingsErrorCode code;
    // Offset of the offending entry in the payload, when available.
    std::size_t byte_offset = 0;
};

// Keep the numeric identifier so unrecognized settings and repeated entries
// survive a decode/encode round trip in their original order.
struct Http2Setting {
    std::uint16_t id = 0;
    std::uint32_t value = 0;
};

struct Http2SettingsPayload {
    bool ack = false;
    std::vector<Http2Setting> entries;
};

template<class T>
using Http2SettingsResult = std::variant<T, Http2SettingsError>;

// These functions handle the SETTINGS payload only. The caller checks the
// frame type and stream ID and carries the ack flag in the frame header.
Http2SettingsResult<Http2SettingsPayload>
decode_http2_settings(std::span<const std::byte> payload, bool ack,
                      Http2SettingsSender sender);

Http2SettingsResult<std::vector<std::byte>>
encode_http2_settings(const Http2SettingsPayload&, Http2SettingsSender sender);

// Serialize all known settings from the connection's settings structure.
// Server messages omit ENABLE_PUSH, which servers cannot send in RFC 7540.
Http2SettingsResult<std::vector<std::byte>>
encode_http2_settings(const Http2Settings&, Http2SettingsSender sender);

// Apply entries in wire order. Unknown identifiers are ignored. An ACK leaves
// the settings unchanged. On error, the destination remains unchanged.
// The connection must separately adjust stream windows for any window delta.
Http2SettingsResult<Http2Settings>
apply_http2_settings(const Http2Settings& current,
                     const Http2SettingsPayload&, Http2SettingsSender sender);

// Protocol defaults for a new peer, before any SETTINGS have been received.
Http2Settings default_http2_peer_settings();

} // namespace cx::http
