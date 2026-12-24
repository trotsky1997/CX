// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_settings.hpp>
#include <cx/http/http2_connection.hpp>

#include <limits>
#include <utility>

namespace cx::http {
namespace {

constexpr std::size_t setting_bytes = 6;
constexpr std::size_t max_payload_bytes = 0xFFFFFF;

std::uint16_t read_u16(std::span<const std::byte> bytes, std::size_t pos) {
    return static_cast<std::uint16_t>(
        (std::to_integer<std::uint16_t>(bytes[pos]) << 8) |
         std::to_integer<std::uint16_t>(bytes[pos + 1]));
}

std::uint32_t read_u32(std::span<const std::byte> bytes, std::size_t pos) {
    return (std::to_integer<std::uint32_t>(bytes[pos]) << 24) |
           (std::to_integer<std::uint32_t>(bytes[pos + 1]) << 16) |
           (std::to_integer<std::uint32_t>(bytes[pos + 2]) << 8) |
            std::to_integer<std::uint32_t>(bytes[pos + 3]);
}

void append_u16(std::vector<std::byte>& out, std::uint16_t value) {
    out.push_back(static_cast<std::byte>((value >> 8) & 0xff));
    out.push_back(static_cast<std::byte>(value & 0xff));
}

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
    out.push_back(static_cast<std::byte>((value >> 24) & 0xff));
    out.push_back(static_cast<std::byte>((value >> 16) & 0xff));
    out.push_back(static_cast<std::byte>((value >> 8) & 0xff));
    out.push_back(static_cast<std::byte>(value & 0xff));
}

bool valid_setting(const Http2Setting& entry, Http2SettingsSender sender,
                   std::size_t offset, Http2SettingsError& error) {
    switch (static_cast<Http2SettingsId>(entry.id)) {
    case Http2SettingsId::enable_push:
        if (sender == Http2SettingsSender::server || entry.value > 1) {
            error = {Http2SettingsErrorCode::protocol_error, offset};
            return false;
        }
        break;
    case Http2SettingsId::initial_window_size:
        if (entry.value > 0x7FFFFFFFu) {
            error = {Http2SettingsErrorCode::flow_control_error, offset};
            return false;
        }
        break;
    case Http2SettingsId::max_frame_size:
        if (entry.value < 16384u || entry.value > 0xFFFFFFu) {
            error = {Http2SettingsErrorCode::protocol_error, offset};
            return false;
        }
        break;
    default:
        break;
    }
    return true;
}

bool valid_payload(const Http2SettingsPayload& payload, Http2SettingsSender sender,
                   Http2SettingsError& error) {
    if ((payload.ack && !payload.entries.empty()) ||
        payload.entries.size() > max_payload_bytes / setting_bytes) {
        error = {Http2SettingsErrorCode::frame_size_error, 0};
        return false;
    }
    for (std::size_t i = 0; i < payload.entries.size(); ++i) {
        if (!valid_setting(payload.entries[i], sender, i * setting_bytes, error))
            return false;
    }
    return true;
}

constexpr std::uint16_t id(Http2SettingsId value) {
    return static_cast<std::uint16_t>(value);
}

} // namespace

Http2SettingsResult<Http2SettingsPayload>
decode_http2_settings(std::span<const std::byte> bytes, bool ack,
                      Http2SettingsSender sender) {
    if (bytes.size() > max_payload_bytes || bytes.size() % setting_bytes != 0 ||
        (ack && !bytes.empty()))
        return Http2SettingsError{Http2SettingsErrorCode::frame_size_error, 0};

    Http2SettingsPayload payload;
    payload.ack = ack;
    payload.entries.reserve(bytes.size() / setting_bytes);
    for (std::size_t pos = 0; pos < bytes.size(); pos += setting_bytes) {
        Http2Setting entry{read_u16(bytes, pos), read_u32(bytes, pos + 2)};
        Http2SettingsError error{};
        if (!valid_setting(entry, sender, pos, error)) return error;
        payload.entries.push_back(entry);
    }
    return payload;
}

Http2SettingsResult<std::vector<std::byte>>
encode_http2_settings(const Http2SettingsPayload& payload, Http2SettingsSender sender) {
    Http2SettingsError error{};
    if (!valid_payload(payload, sender, error)) return error;
    std::vector<std::byte> bytes;
    bytes.reserve(payload.entries.size() * setting_bytes);
    for (const auto& entry : payload.entries) {
        append_u16(bytes, entry.id);
        append_u32(bytes, entry.value);
    }
    return bytes;
}

Http2SettingsResult<std::vector<std::byte>>
encode_http2_settings(const Http2Settings& settings, Http2SettingsSender sender) {
    Http2SettingsPayload payload;
    payload.entries.push_back({id(Http2SettingsId::header_table_size), settings.header_table_size});
    if (sender == Http2SettingsSender::client)
        payload.entries.push_back({id(Http2SettingsId::enable_push), settings.enable_push ? 1u : 0u});
    payload.entries.push_back({id(Http2SettingsId::max_concurrent_streams), settings.max_concurrent_streams});
    payload.entries.push_back({id(Http2SettingsId::initial_window_size), settings.initial_window_size});
    payload.entries.push_back({id(Http2SettingsId::max_frame_size), settings.max_frame_size});
    payload.entries.push_back({id(Http2SettingsId::max_header_list_size), settings.max_header_list_size});
    return encode_http2_settings(payload, sender);
}

Http2SettingsResult<Http2Settings>
apply_http2_settings(const Http2Settings& current, const Http2SettingsPayload& payload,
                     Http2SettingsSender sender) {
    Http2SettingsError error{};
    if (!valid_payload(payload, sender, error)) return error;
    Http2Settings result = current;
    for (const auto& entry : payload.entries) {
        switch (static_cast<Http2SettingsId>(entry.id)) {
        case Http2SettingsId::header_table_size:
            result.header_table_size = entry.value;
            break;
        case Http2SettingsId::enable_push:
            result.enable_push = entry.value != 0;
            break;
        case Http2SettingsId::max_concurrent_streams:
            result.max_concurrent_streams = entry.value;
            break;
        case Http2SettingsId::initial_window_size:
            result.initial_window_size = entry.value;
            break;
        case Http2SettingsId::max_frame_size:
            result.max_frame_size = entry.value;
            break;
        case Http2SettingsId::max_header_list_size:
            result.max_header_list_size = entry.value;
            break;
        default:
            break;
        }
    }
    return result;
}

Http2Settings default_http2_peer_settings() {
    Http2Settings settings;
    settings.header_table_size = 4096;
    settings.enable_push = true;
    settings.max_concurrent_streams = (std::numeric_limits<std::uint32_t>::max)();
    settings.initial_window_size = 65535;
    settings.max_frame_size = 16384;
    settings.max_header_list_size = (std::numeric_limits<std::uint32_t>::max)();
    return settings;
}

} // namespace cx::http
