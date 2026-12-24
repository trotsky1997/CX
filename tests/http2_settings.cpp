// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_connection.hpp>
#include <cx/http/http2_settings.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <variant>
#include <vector>

namespace {

using namespace cx::http;
using Sender = Http2SettingsSender;
using Code = Http2SettingsErrorCode;
using Bytes = std::vector<std::byte>;

void require(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        std::abort();
    }
}
#define REQUIRE(expression) require(static_cast<bool>(expression), #expression, __LINE__)

template<class T>
T value(Http2SettingsResult<T> result) {
    REQUIRE(std::holds_alternative<T>(result));
    return std::get<T>(std::move(result));
}

template<class T>
void expect_error(const Http2SettingsResult<T>& result, Code code, std::size_t offset = 0) {
    REQUIRE(std::holds_alternative<Http2SettingsError>(result));
    const auto error = std::get<Http2SettingsError>(result);
    REQUIRE(error.code == code);
    REQUIRE(error.byte_offset == offset);
}

Bytes bytes(std::initializer_list<unsigned> input) {
    Bytes result;
    for (unsigned n : input) result.push_back(static_cast<std::byte>(n));
    return result;
}

Http2SettingsPayload one(Http2SettingsId id, std::uint32_t v) {
    return {false, {{static_cast<std::uint16_t>(id), v}}};
}

void test_wire_and_unknowns() {
    const auto wire = bytes({
        0, 1, 0, 0, 0x10, 0,
        0x12, 0x34, 0x89, 0xab, 0xcd, 0xef,
        0, 1, 0, 0, 0, 42,
        0, 2, 0, 0, 0, 0
    });
    const auto decoded = value(decode_http2_settings(wire, false, Sender::client));
    REQUIRE(!decoded.ack);
    REQUIRE(decoded.entries.size() == 4);
    REQUIRE(decoded.entries[1].id == 0x1234);
    REQUIRE(decoded.entries[1].value == 0x89abcdefu);
    REQUIRE(value(encode_http2_settings(decoded, Sender::client)) == wire);
    const auto applied = value(apply_http2_settings(default_http2_peer_settings(), decoded, Sender::client));
    REQUIRE(applied.header_table_size == 42);
    REQUIRE(!applied.enable_push);
    REQUIRE(applied.initial_window_size == 65535);
}

void test_ack_and_empty() {
    const Bytes empty;
    const auto ack = value(decode_http2_settings(empty, true, Sender::server));
    const auto ordinary = value(decode_http2_settings(empty, false, Sender::server));
    REQUIRE(ack.ack);
    REQUIRE(!ordinary.ack);
    REQUIRE(value(encode_http2_settings(ack, Sender::server)).empty());
    const auto current = default_http2_peer_settings();
    const auto unchanged = value(apply_http2_settings(current, ack, Sender::server));
    REQUIRE(unchanged.enable_push == current.enable_push);
    REQUIRE(unchanged.max_concurrent_streams == current.max_concurrent_streams);
    expect_error(decode_http2_settings(bytes({0}), true, Sender::client), Code::frame_size_error);
    expect_error(decode_http2_settings(bytes({0, 1, 0, 0, 0, 0}), true, Sender::client), Code::frame_size_error);
    auto invalid = one(Http2SettingsId::header_table_size, 1);
    invalid.ack = true;
    expect_error(encode_http2_settings(invalid, Sender::client), Code::frame_size_error);
    expect_error(apply_http2_settings(current, invalid, Sender::client), Code::frame_size_error);
}

void test_ranges() {
    expect_error(decode_http2_settings(bytes({0, 1, 0, 0, 0}), false, Sender::client), Code::frame_size_error);
    REQUIRE(std::holds_alternative<Bytes>(encode_http2_settings(one(Http2SettingsId::enable_push, 1), Sender::client)));
    expect_error(encode_http2_settings(one(Http2SettingsId::enable_push, 2), Sender::client), Code::protocol_error);
    expect_error(decode_http2_settings(bytes({0, 2, 0, 0, 0, 0}), false, Sender::server), Code::protocol_error);
    for (const auto window : {0u, 0x7fffffffu}) {
        const auto wire = value(encode_http2_settings(one(Http2SettingsId::initial_window_size, window), Sender::client));
        REQUIRE(value(decode_http2_settings(wire, false, Sender::client)).entries[0].value == window);
    }
    expect_error(encode_http2_settings(one(Http2SettingsId::initial_window_size, 0x80000000u), Sender::client), Code::flow_control_error);
    expect_error(decode_http2_settings(bytes({0, 4, 0x80, 0, 0, 0}), false, Sender::client), Code::flow_control_error);
    for (const auto size : {16384u, 0xffffffu}) {
        const auto wire = value(encode_http2_settings(one(Http2SettingsId::max_frame_size, size), Sender::server));
        REQUIRE(value(decode_http2_settings(wire, false, Sender::server)).entries[0].value == size);
    }
    for (const auto size : {0u, 16383u, 0x1000000u})
        expect_error(encode_http2_settings(one(Http2SettingsId::max_frame_size, size), Sender::client), Code::protocol_error);
    expect_error(decode_http2_settings(bytes({0, 5, 0, 0, 0x3f, 0xff}), false, Sender::client), Code::protocol_error);
}

void test_typed_settings() {
    const auto defaults = default_http2_peer_settings();
    REQUIRE(defaults.enable_push);
    REQUIRE(defaults.header_table_size == 4096);
    REQUIRE(defaults.max_concurrent_streams == (std::numeric_limits<std::uint32_t>::max)());
    REQUIRE(defaults.max_header_list_size == (std::numeric_limits<std::uint32_t>::max)());
    Http2Settings settings;
    settings.header_table_size = 0xffffffffu;
    settings.enable_push = false;
    settings.max_concurrent_streams = 0;
    settings.initial_window_size = 123456;
    settings.max_frame_size = 32768;
    settings.max_header_list_size = 1234;
    const auto client_wire = value(encode_http2_settings(settings, Sender::client));
    REQUIRE(client_wire.size() == 36);
    const auto client = value(decode_http2_settings(client_wire, false, Sender::client));
    const auto restored = value(apply_http2_settings(defaults, client, Sender::client));
    REQUIRE(restored.header_table_size == settings.header_table_size);
    REQUIRE(restored.enable_push == settings.enable_push);
    REQUIRE(restored.max_concurrent_streams == settings.max_concurrent_streams);
    REQUIRE(restored.initial_window_size == settings.initial_window_size);
    REQUIRE(restored.max_frame_size == settings.max_frame_size);
    REQUIRE(restored.max_header_list_size == settings.max_header_list_size);
    const auto server_wire = value(encode_http2_settings(settings, Sender::server));
    REQUIRE(server_wire.size() == 30);
    const auto server = value(decode_http2_settings(server_wire, false, Sender::server));
    for (const auto& entry : server.entries) REQUIRE(entry.id != 2);
    REQUIRE(value(apply_http2_settings(defaults, server, Sender::server)).enable_push);
    settings.max_frame_size = 1;
    expect_error(encode_http2_settings(settings, Sender::server), Code::protocol_error, 18);
}

void test_atomic_validation() {
    const auto current = default_http2_peer_settings();
    Http2SettingsPayload payload{false, {{1, 10}, {4, 0x80000000u}, {1, 20}}};
    expect_error(apply_http2_settings(current, payload, Sender::client), Code::flow_control_error, 6);
    REQUIRE(current.header_table_size == 4096);
    expect_error(encode_http2_settings(payload, Sender::client), Code::flow_control_error, 6);
    expect_error(decode_http2_settings(bytes({0, 1, 0, 0, 0, 10, 0, 4, 0x80, 0, 0, 0}), false, Sender::client), Code::flow_control_error, 6);
    payload.entries[1].value = 0;
    const auto applied = value(apply_http2_settings(current, payload, Sender::client));
    REQUIRE(applied.initial_window_size == 0);
    REQUIRE(applied.header_table_size == 20);
}

} // namespace

int main() {
    test_wire_and_unknowns();
    test_ack_and_empty();
    test_ranges();
    test_typed_settings();
    test_atomic_validation();
    return 0;
}
