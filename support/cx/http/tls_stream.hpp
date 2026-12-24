#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/tls.hpp>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#endif

namespace cx::http {

inline constexpr std::size_t default_stream_max_request_bytes = 16u * 1024u * 1024u;
inline constexpr std::size_t default_stream_max_write_bytes = 256u * 1024u;
inline constexpr std::size_t default_stream_max_response_bytes = 64u * 1024u * 1024u;
inline constexpr std::size_t default_stream_max_status_line_bytes = 8192;
inline constexpr std::size_t default_stream_max_header_line_bytes = 16384;

enum class StreamErrorCode {
    unsupported,
    invalid_url,
    invalid_request,
    tls_config,
    tls_verify,
    connect,
    timeout,
    redirect_blocked,
    too_many_redirects,
    header_limit,
    invalid_response,
    body_limit,
    transfer,
    sink_error,
    sink_exception,
};

struct StreamError {
    StreamErrorCode code = StreamErrorCode::transfer;
    std::string operation;
    std::string message;
    int native_error = 0;
    std::exception_ptr exception;
};

struct StreamResponseHead {
    unsigned status = 0;
    std::string reason;
    std::string version;
    Headers headers;
};

struct StreamReport {
    StreamResponseHead head;
    std::uint64_t body_bytes = 0;
    std::uint64_t body_chunks = 0;
    std::size_t header_bytes = 0;
    unsigned redirect_count = 0;
};

struct TlsStreamOptions {
    TlsOptions tls;
    HeaderOptions response_headers;
    std::size_t max_request_bytes = default_stream_max_request_bytes;
    std::size_t max_write_bytes = default_stream_max_write_bytes;
    std::size_t max_response_bytes = default_stream_max_response_bytes;
    std::size_t max_status_line_bytes = default_stream_max_status_line_bytes;
    std::size_t max_header_line_bytes = default_stream_max_header_line_bytes;
};

using StreamWriteCallback = std::function<Result<void, StreamError>(std::span<const std::byte>)>;
using StreamHeadCallback = std::function<Result<void, StreamError>(const StreamResponseHead&)>;

[[nodiscard]] bool tls_stream_supported() noexcept;

Result<StreamReport, StreamError> request_tls_stream(
    std::string_view url,
    Request request,
    StreamWriteCallback on_chunk,
    TlsStreamOptions options = {},
    StreamHeadCallback on_head = {});

} // namespace cx::http
