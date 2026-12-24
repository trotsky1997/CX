// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_settings_peer.hpp>

#include <cassert>
#include <cstddef>
#include <variant>

using namespace cx::http;

namespace {

Http2Frame ack_frame() {
    Http2Frame frame;
    frame.type = 0x4;
    frame.flags = 0x1;
    frame.stream_id = 0;
    return frame;
}

template<class T>
void expect_error(const Http2SettingsResult<T>& result, Http2SettingsErrorCode code) {
    const auto* error = std::get_if<Http2SettingsError>(&result);
    assert(error != nullptr);
    assert(error->code == code);
}

Http2SettingsPayload settings_with(std::uint16_t id, std::uint32_t value) {
    Http2SettingsPayload payload;
    payload.entries.push_back({id, value});
    return payload;
}

void test_fifo_and_ownership() {
    Http2SettingsPeer peer(Http2SettingsSender::server, 2);
    const auto initial = peer.acknowledged_settings();
    auto first = settings_with(0x1, 128);
    first.entries.push_back({0xffff, 42});
    first.entries.push_back({0x1, 256});
    auto second = settings_with(0x4, 32768);

    auto sent_first = peer.send_settings(first);
    assert(std::holds_alternative<Http2Frame>(sent_first));
    const auto& frame = std::get<Http2Frame>(sent_first);
    assert(frame.type == 0x4 && frame.flags == 0 && frame.stream_id == 0);
    assert(frame.payload.size() == 18);
    auto decoded = decode_http2_settings(frame.payload, false, Http2SettingsSender::server);
    assert(std::holds_alternative<Http2SettingsPayload>(decoded));
    const auto& entries = std::get<Http2SettingsPayload>(decoded).entries;
    assert(entries.size() == 3 && entries[1].id == 0xffff);
    assert(entries[2].value == 256);
    auto sent_second = peer.send_settings(second);
    assert(std::holds_alternative<Http2Frame>(sent_second));
    first.entries.clear();
    second.entries[0].value = 1;
    assert(peer.outstanding() == 2);
    assert(peer.acknowledged_settings().header_table_size == initial.header_table_size);
    assert(peer.acknowledged_settings().initial_window_size == initial.initial_window_size);

    auto ack1 = peer.receive_ack(ack_frame());
    assert(std::holds_alternative<Http2Settings>(ack1));
    assert(std::get<Http2Settings>(ack1).header_table_size == 256);
    assert(peer.outstanding() == 1);
    auto ack2 = peer.receive_ack(ack_frame());
    assert(std::holds_alternative<Http2Settings>(ack2));
    assert(std::get<Http2Settings>(ack2).initial_window_size == 32768);
    assert(peer.acknowledged_settings().header_table_size == 256);
    assert(peer.outstanding() == 0);
    expect_error(peer.receive_ack(ack_frame()), Http2SettingsErrorCode::protocol_error);
}

void test_limits_and_invalid_frames() {
    Http2SettingsPeer peer(Http2SettingsSender::server, 1);
    auto payload = settings_with(0x5, 32768);
    auto sent = peer.send_settings(payload);
    assert(std::holds_alternative<Http2Frame>(sent));
    expect_error(peer.send_settings(payload), Http2SettingsErrorCode::protocol_error);
    assert(peer.outstanding() == 1 && peer.max_outstanding() == 1);

    auto frame = ack_frame();
    frame.stream_id = 1;
    expect_error(peer.receive_ack(frame), Http2SettingsErrorCode::protocol_error);
    frame = ack_frame();
    frame.type = 0x6;
    expect_error(peer.receive_ack(frame), Http2SettingsErrorCode::protocol_error);
    frame = ack_frame();
    frame.flags = 0;
    expect_error(peer.receive_ack(frame), Http2SettingsErrorCode::protocol_error);
    frame = ack_frame();
    frame.payload.push_back(std::byte{0});
    expect_error(peer.receive_ack(frame), Http2SettingsErrorCode::frame_size_error);
    assert(peer.outstanding() == 1);

    frame = ack_frame();
    frame.flags |= 0x80; // Unknown flags are ignored.
    auto ack = peer.receive_ack(frame);
    assert(std::holds_alternative<Http2Settings>(ack));
    assert(peer.acknowledged_settings().max_frame_size == 32768);
    auto sent_again = peer.send_settings(payload);
    assert(std::holds_alternative<Http2Frame>(sent_again));
    assert(peer.outstanding() == 1);

    Http2SettingsPeer disabled(Http2SettingsSender::server, 0);
    expect_error(disabled.send_settings(payload), Http2SettingsErrorCode::protocol_error);
    assert(disabled.outstanding() == 0);
}

void test_invalid_settings_and_empty_settings() {
    Http2SettingsPeer peer(Http2SettingsSender::server, 2);
    auto invalid = settings_with(0x5, 1);
    auto rejected = peer.send_settings(invalid);
    assert(std::holds_alternative<Http2SettingsError>(rejected));
    assert(peer.outstanding() == 0);

    auto forbidden = settings_with(0x2, 1);
    rejected = peer.send_settings(forbidden);
    assert(std::holds_alternative<Http2SettingsError>(rejected));
    assert(peer.outstanding() == 0);

    Http2SettingsPayload empty;
    empty.ack = true;
    expect_error(peer.send_settings(empty), Http2SettingsErrorCode::protocol_error);
    empty.ack = false;
    auto sent = peer.send_settings(empty);
    assert(std::holds_alternative<Http2Frame>(sent));
    assert(std::get<Http2Frame>(sent).payload.empty());
    assert(peer.outstanding() == 1);
    auto ack = peer.receive_ack(ack_frame());
    assert(std::holds_alternative<Http2Settings>(ack));
    assert(peer.outstanding() == 0);
}

} // namespace

int main() {
    test_fifo_and_ownership();
    test_limits_and_invalid_frames();
    test_invalid_settings_and_empty_settings();
}
