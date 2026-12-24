// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/http2_frame.hpp>
#include <cx/http/http2_graceful_goaway.hpp>
#include <cx/http/hpack.hpp>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#endif

namespace cx::http {

enum class Http2ConnectionErrorCode {
    protocol_error,
    frame_size_error,
    flow_control_error,
    stream_closed,
    stream_limit,
    header_block_too_large,
    body_too_large,
    hpack_error,
    connection_closed
};

struct Http2ConnectionError {
    Http2ConnectionErrorCode code;
    std::uint32_t stream_id = 0;
};

struct Http2ConnectionOptions {
    std::size_t max_active_streams = 100;
    std::size_t max_header_block_bytes = 65536;
    std::size_t max_header_list_bytes = 65536;
    std::size_t max_header_fields = 128;
    std::size_t max_body_bytes = 16u * 1024u * 1024u;
    std::uint32_t initial_stream_window = 65535;
    std::uint32_t connection_window = 65535;
    std::uint32_t max_frame_size = 16384;
    std::uint32_t header_table_size = 4096;
    bool defer_receive_credit = false;
};

struct Http2Settings {
    std::uint32_t header_table_size = 4096;
    bool enable_push = false;
    std::uint32_t max_concurrent_streams = 100;
    std::uint32_t initial_window_size = 65535;
    std::uint32_t max_frame_size = 16384;
    std::uint32_t max_header_list_size = 65536;
};

enum class Http2EventType { headers, data, end_stream, reset_stream, ping, goaway, trailers, priority };
struct Http2Event {
    Http2EventType type;
    std::uint32_t stream_id = 0;
    std::vector<hpack::Field> headers;
    std::vector<std::byte> data;
    std::uint32_t error_code = 0;
    std::uint32_t last_stream_id = 0;
    std::string debug;
    std::uint32_t priority_dependency = 0;
    std::uint16_t priority_weight = 16;
    bool priority_exclusive = false;
    std::size_t flow_bytes=0; // Full DATA payload, including padding.
};

// Server-side HTTP/2 protocol state. The transport owns framing, sockets, and
// scheduling; callers pass decoded frames and drain generated frames/events.
class Http2Connection {
public:
    explicit Http2Connection(Http2ConnectionOptions = {});

    Result<void, Http2ConnectionError> receive(const Http2Frame&);
    std::vector<Http2Frame> take_outbound();
    std::vector<Http2Event> take_events();

    void send_settings(const Http2Settings& = {});
    std::size_t outstanding_settings() const noexcept{return local_settings_pending_.size();}
    const Http2Settings& acknowledged_settings() const noexcept{return acknowledged_settings_;}
    void graceful_shutdown(std::uint32_t error_code = 0, std::string debug = {});
    bool closed() const noexcept;
    std::uint32_t last_client_stream_id() const noexcept;
    std::size_t active_streams() const noexcept;
    const Http2Settings& peer_settings() const noexcept { return peer_; }
    std::int64_t send_connection_window() const noexcept { return send_connection_window_; }
    std::int64_t send_stream_window(std::uint32_t id) const noexcept;
    Result<void,Http2ConnectionError> sent(std::uint32_t id,std::size_t data_bytes,bool end_stream);
    Result<void,Http2ConnectionError> consume(std::uint32_t id,std::size_t flow_bytes);
    void discard_stream(std::uint32_t id);

private:
    struct Stream {
        std::int64_t window = 65535;
        std::size_t body_bytes = 0;
        std::uint32_t receive_pending = 0;
        bool headers_seen = false;
        bool remote_closed = false;
        bool reset = false;
        std::int64_t send_window = 65535;
        bool local_closed = false;
    };
    Result<void, Http2ConnectionError> receive_headers(const Http2Frame&);
    Result<void, Http2ConnectionError> finish_header_block(std::uint32_t, bool);
    void queue_window_update(std::uint32_t, std::uint32_t);
    void queue_rst(std::uint32_t, std::uint32_t);

    Http2ConnectionOptions options_;
    hpack::Decoder decoder_;
    std::vector<Http2Frame> outbound_;
    std::vector<Http2Event> events_;
    std::vector<std::pair<std::uint32_t, Stream>> streams_;
    std::vector<std::byte> header_block_;
    std::uint32_t continuation_stream_ = 0;
    std::uint32_t last_client_stream_id_ = 0;
    std::int64_t connection_window_ = 65535;
    std::int64_t send_connection_window_ = 65535;
    Http2Settings peer_{};
    Http2Settings acknowledged_settings_{};
    std::vector<Http2Settings> local_settings_pending_;
    bool continuation_end_stream_ = false;
    Http2GracefulGoaway drain_;
    bool shutdown_ = false;
    bool closed_ = false;
};

} // namespace cx::http
