// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/http/chunk_stream.hpp"
#include "cx/http/chunk.hpp"
#include "cx/http/codec.hpp"
#include "cx/http/headers.hpp"
#include "cx/net/tcp.hpp"
#endif

#include <cstddef>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::http {
namespace {

struct StreamProgress {
    std::size_t head_bytes_sent = 0;
    std::size_t payload_bytes_sent = 0;
    std::size_t wire_bytes_sent = 0;
    std::size_t chunks_encoded = 0;
    std::size_t chunks_sent = 0;
    bool head_sent = false;
};

constexpr char ascii_lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_lower(a[i]) != ascii_lower(b[i])) {
            return false;
        }
    }
    return true;
}

std::string_view trim_ows(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) {
        sv.remove_suffix(1);
    }
    return sv;
}

bool is_valid_http_status(unsigned status) noexcept {
    return status >= 100 && status <= 599;
}

bool is_informational_status(unsigned status) noexcept {
    return status >= 100 && status <= 199;
}

bool status_permits_payload(unsigned status) noexcept {
    return is_valid_http_status(status) &&
           !is_informational_status(status) &&
           status != 204 &&
           status != 304;
}

template <typename Entry>
std::string_view entry_name(const Entry& e) {
    if constexpr (requires { e.name; }) {
        return std::string_view{e.name};
    } else if constexpr (requires { e.first; }) {
        return std::string_view{e.first};
    } else {
        return {};
    }
}

template <typename Entry>
std::string_view entry_value(const Entry& e) {
    if constexpr (requires { e.value; }) {
        return std::string_view{e.value};
    } else if constexpr (requires { e.second; }) {
        return std::string_view{e.second};
    } else {
        return {};
    }
}

template <typename HeadersT, typename Fn>
void for_each_header(const HeadersT& headers, Fn&& fn) {
    if constexpr (requires { headers.begin(); headers.end(); }) {
        for (const auto& entry : headers) {
            fn(entry_name(entry), entry_value(entry));
        }
    } else if constexpr (requires { headers.entries(); }) {
        for (const auto& entry : headers.entries()) {
            fn(entry_name(entry), entry_value(entry));
        }
    } else if constexpr (requires { headers.fields(); }) {
        for (const auto& entry : headers.fields()) {
            fn(entry_name(entry), entry_value(entry));
        }
    } else if constexpr (requires { headers.items(); }) {
        for (const auto& entry : headers.items()) {
            fn(entry_name(entry), entry_value(entry));
        }
    }
}

template <typename HeadersT>
bool headers_empty(const HeadersT& headers) {
    if constexpr (requires { headers.empty(); }) {
        return headers.empty();
    } else if constexpr (requires { headers.size(); }) {
        return headers.size() == 0;
    } else {
        bool empty = true;
        for_each_header(headers, [&](std::string_view, std::string_view) { empty = false; });
        return empty;
    }
}

template <typename HeadersT>
void remove_header_ci(HeadersT& headers, std::string_view target) {
    if constexpr (requires { headers.remove_all(target); }) {
        (void)headers.remove_all(target);
    } else if constexpr (requires { headers.remove(target); }) {
        (void)headers.remove(target);
    } else if constexpr (requires { headers.remove(std::string(target)); }) {
        (void)headers.remove(std::string(target));
    } else if constexpr (requires { headers.erase(target); }) {
        (void)headers.erase(target);
    } else if constexpr (requires { headers.erase(std::string(target)); }) {
        (void)headers.erase(std::string(target));
    } else if constexpr (requires { headers.begin(); headers.end(); headers.erase(headers.begin()); }) {
        for (auto it = headers.begin(); it != headers.end();) {
            if (ascii_iequals(entry_name(*it), target)) {
                it = headers.erase(it);
            } else {
                ++it;
            }
        }
    }
}

template <typename HeadersT>
void set_header_ci(HeadersT& headers, std::string_view name, std::string_view value) {
    remove_header_ci(headers, name);
    if constexpr (requires { headers.set(name, value); }) {
        (void)headers.set(name, value);
    } else if constexpr (requires { headers.set(std::string(name), std::string(value)); }) {
        (void)headers.set(std::string(name), std::string(value));
    } else if constexpr (requires { headers.add(name, value); }) {
        (void)headers.add(name, value);
    } else if constexpr (requires { headers.add(std::string(name), std::string(value)); }) {
        (void)headers.add(std::string(name), std::string(value));
    } else if constexpr (requires { headers.append(name, value); }) {
        (void)headers.append(name, value);
    } else if constexpr (requires { headers.emplace_back(std::string(name), std::string(value)); }) {
        headers.emplace_back(std::string(name), std::string(value));
    } else if constexpr (requires { headers.push_back({std::string(name), std::string(value)}); }) {
        headers.push_back({std::string(name), std::string(value)});
    }
}

struct NetErrorInfo {
    std::string detail;
    int native_error = 0;
};

template <typename Err>
NetErrorInfo extract_net_error_info(const Err& err) {
    NetErrorInfo info;
    if constexpr (requires { err.native_error; }) {
        info.native_error = static_cast<int>(err.native_error);
    } else if constexpr (requires { err.os_error; }) {
        info.native_error = static_cast<int>(err.os_error);
    }
    if constexpr (requires { to_string(err); }) {
        info.detail = std::string(to_string(err));
    } else if constexpr (requires { err.message; }) {
        info.detail = std::string(err.message);
    } else if constexpr (requires { err.operation; }) {
        info.detail = std::string(err.operation);
    } else if constexpr (requires { err.code; }) {
        if constexpr (requires { to_string(err.code); }) {
            info.detail = std::string(to_string(err.code));
        } else if constexpr (std::is_integral_v<std::remove_cvref_t<decltype(err.code)>> ||
                      std::is_enum_v<std::remove_cvref_t<decltype(err.code)>>) {
            info.detail = "net error code " +
                          std::to_string(static_cast<long long>(err.code));
        }
    }
    return info;
}

std::string format_sent_summary(const StreamProgress& p) {
    return std::to_string(p.wire_bytes_sent) + " wire bytes already sent (" +
           std::to_string(p.head_bytes_sent) + " head bytes, " +
           std::to_string(p.chunks_sent) + " complete chunks, " +
           std::to_string(p.payload_bytes_sent) + " payload bytes)";
}

ChunkStreamError make_error(
    ChunkStreamErrorCode code,
    std::string message,
    const StreamProgress& p) {
    ChunkStreamError err;
    err.code = code;
    err.message = std::move(message);
    err.head_bytes_sent = p.head_bytes_sent;
    err.payload_bytes_sent = p.payload_bytes_sent;
    err.wire_bytes_sent = p.wire_bytes_sent;
    err.chunks_encoded = p.chunks_encoded;
    err.chunks_sent = p.chunks_sent;
    err.head_sent = p.head_sent;
    return err;
}

ChunkStreamError map_serialize_error(SerializeError se, const StreamProgress& p) {
    ChunkStreamErrorCode code = ChunkStreamErrorCode::invalid_head;
    std::string desc = "response head serialization failed";
    switch (se.code) {
        case ProtocolErrorCode::limit_exceeded:
            code = ChunkStreamErrorCode::head_too_large;
            desc = "response head exceeded serializer limits";
            break;
        case ProtocolErrorCode::unsupported_transfer_encoding:
            code = ChunkStreamErrorCode::invalid_framing;
            desc = "unsupported Transfer-Encoding in response head";
            break;
        case ProtocolErrorCode::ambiguous_framing:
            code = ChunkStreamErrorCode::invalid_framing;
            desc = "ambiguous framing in response head";
            break;
        case ProtocolErrorCode::invalid_framing:
            code = ChunkStreamErrorCode::invalid_framing;
            desc = "invalid framing in response head";
            break;
        case ProtocolErrorCode::malformed_status:
            desc = "malformed HTTP status code in response head";
            break;
        case ProtocolErrorCode::malformed_version:
            desc = "malformed HTTP version in response head";
            break;
        case ProtocolErrorCode::malformed_header:
            desc = "malformed header in response head";
            break;
        case ProtocolErrorCode::invalid_content_length:
            desc = "invalid Content-Length in response head";
            break;
        case ProtocolErrorCode::conflicting_content_length:
            desc = "conflicting Content-Length in response head";
            break;
        case ProtocolErrorCode::malformed_line:
        case ProtocolErrorCode::malformed_method:
        case ProtocolErrorCode::malformed_target:
            desc = "malformed response head";
            break;
    }
    ChunkStreamError err = make_error(code, desc + " (" + format_sent_summary(p) + ")", p);
    err.protocol_error = se.code;
    return err;
}

ChunkStreamError map_chunk_error(ChunkError ce, const StreamProgress& p) {
    ChunkStreamErrorCode code = ChunkStreamErrorCode::encoder_failed;
    switch (ce) {
        case ChunkError::chunk_too_large:
        case ChunkError::payload_limit_exceeded:
        case ChunkError::output_limit_exceeded:
        case ChunkError::too_many_chunks:
            code = ChunkStreamErrorCode::limit_exceeded;
            break;
        case ChunkError::invalid_trailer_name:
        case ChunkError::invalid_trailer_value:
        case ChunkError::too_many_trailers:
        case ChunkError::trailers_too_large:
            code = ChunkStreamErrorCode::invalid_trailers;
            break;
        case ChunkError::already_finished:
        case ChunkError::encoder_failed:
            code = ChunkStreamErrorCode::encoder_failed;
            break;
    }
    std::string msg = std::string(to_string(ce)) + " after " + format_sent_summary(p);
    ChunkStreamError err = make_error(code, std::move(msg), p);
    err.chunk_error = ce;
    return err;
}

Result<void, ChunkStreamError> write_all(
    ServerTransport& stream,
    std::span<const std::byte> data,
    std::string_view phase,
    std::size_t max_zero_writes,
    StreamProgress& progress,
    bool count_as_head) {
    std::size_t offset = 0;
    std::size_t consecutive_zero_writes = 0;

    while (offset < data.size()) {
        const auto slice = data.subspan(offset);
        auto res = stream.write_some(slice);
        if (!res.has_value()) {
            const NetErrorInfo info = extract_net_error_info(res.error());
            std::string msg = "stream write failed during " + std::string(phase);
            if (!info.detail.empty()) {
                msg += " (" + info.detail + ")";
            }
            msg += " after " + format_sent_summary(progress);
            ChunkStreamError err = make_error(ChunkStreamErrorCode::write_failed, std::move(msg), progress);
            err.native_error = info.native_error;
            return std::unexpected(std::move(err));
        }

        const std::size_t written = *res;
        if (written == 0) {
            if (consecutive_zero_writes >= max_zero_writes) {
                std::string msg = "stream write returned 0 bytes during " + std::string(phase) +
                                  " after " + format_sent_summary(progress);
                return std::unexpected(
                    make_error(ChunkStreamErrorCode::zero_write, std::move(msg), progress));
            }
            ++consecutive_zero_writes;
            continue;
        }

        if (written > slice.size()) {
            std::string msg = "stream write reported more bytes than requested during " +
                              std::string(phase) + " after " + format_sent_summary(progress);
            return std::unexpected(
                make_error(ChunkStreamErrorCode::write_failed, std::move(msg), progress));
        }

        consecutive_zero_writes = 0;
        offset += written;
        progress.wire_bytes_sent += written;
        if (count_as_head) {
            progress.head_bytes_sent += written;
        }
    }

    return {};
}

Result<std::string, ChunkStreamError> prepare_and_serialize_head(
    ResponseHead& head,
    const ChunkStreamOptions& options,
    bool& out_send_chunked_body,
    const StreamProgress& progress) {
    const bool valid_status = is_valid_http_status(head.status);
    const bool permits_payload = status_permits_payload(head.status);
    out_send_chunked_body = permits_payload && !options.head_request;

    if (valid_status && permits_payload) {
        if (head.version == "HTTP/1.0" ||
            head.version.starts_with("HTTP/2") ||
            head.version.starts_with("HTTP/3")) {
            ChunkStreamError err = make_error(
                ChunkStreamErrorCode::invalid_framing,
                "chunked transfer-coding requires HTTP/1.1, got '" + head.version + "'",
                progress);
            err.protocol_error = ProtocolErrorCode::invalid_framing;
            return std::unexpected(std::move(err));
        }

        std::size_t te_count = 0;
        bool unsupported_te = false;
        for_each_header(head.headers, [&](std::string_view name, std::string_view value) {
            if (ascii_iequals(name, "transfer-encoding")) {
                ++te_count;
                if (!ascii_iequals(trim_ows(value), "chunked")) {
                    unsupported_te = true;
                }
            }
        });

        if (unsupported_te || te_count > 1) {
            ChunkStreamError err = make_error(
                ChunkStreamErrorCode::invalid_framing,
                unsupported_te
                    ? "existing Transfer-Encoding cannot be combined with chunked encoding"
                    : "duplicate Transfer-Encoding headers in response head",
                progress);
            err.protocol_error = te_count > 1
                ? ProtocolErrorCode::invalid_framing
                : ProtocolErrorCode::unsupported_transfer_encoding;
            return std::unexpected(std::move(err));
        }

        remove_header_ci(head.headers, "content-length");
        set_header_ci(head.headers, "Transfer-Encoding", "chunked");
    } else if (valid_status) {
        bool has_te = false;
        bool has_cl = false;
        for_each_header(head.headers, [&](std::string_view name, std::string_view) {
            if (ascii_iequals(name, "transfer-encoding")) {
                has_te = true;
            } else if (ascii_iequals(name, "content-length")) {
                has_cl = true;
            }
        });

        if (has_te) {
            ChunkStreamError err = make_error(
                ChunkStreamErrorCode::invalid_framing,
                "Transfer-Encoding is forbidden for status " + std::to_string(head.status),
                progress);
            err.protocol_error = ProtocolErrorCode::invalid_framing;
            return std::unexpected(std::move(err));
        }

        if (has_cl && (is_informational_status(head.status) || head.status == 204)) {
            ChunkStreamError err = make_error(
                ChunkStreamErrorCode::invalid_framing,
                "Content-Length is forbidden for status " + std::to_string(head.status),
                progress);
            err.protocol_error = ProtocolErrorCode::invalid_framing;
            return std::unexpected(std::move(err));
        }
    }

    // Validate trailers upfront via ChunkEncoder before writing any bytes to the socket.
    if (out_send_chunked_body) {
        ChunkEncoder probe(options.chunk);
        auto probe_res = probe.finish(options.trailers);
        if (!probe_res.has_value()) {
            return std::unexpected(map_chunk_error(probe_res.error(), progress));
        }
    } else if (!headers_empty(options.trailers)) {
        ChunkOptions trailer_check = options.chunk;
        trailer_check.max_encoded_bytes = std::numeric_limits<std::size_t>::max();
        ChunkEncoder probe(trailer_check);
        auto probe_res = probe.finish(options.trailers);
        if (!probe_res.has_value()) {
            return std::unexpected(map_chunk_error(probe_res.error(), progress));
        }
    }

    auto serialized = serialize_response_head(
        head.status, head.reason, head.version, head.headers);
    if (!serialized.has_value()) {
        return std::unexpected(map_serialize_error(serialized.error(), progress));
    }

    if (options.head.max_head_bytes > 0 && serialized->size() > options.head.max_head_bytes) {
        ChunkStreamError err = make_error(
            ChunkStreamErrorCode::head_too_large,
            "serialized response head (" + std::to_string(serialized->size()) +
                " bytes) exceeds max_head_bytes (" +
                std::to_string(options.head.max_head_bytes) + ")",
            progress);
        err.protocol_error = ProtocolErrorCode::limit_exceeded;
        return std::unexpected(std::move(err));
    }

    if (options.max_total_bytes > 0 && serialized->size() > options.max_total_bytes) {
        return std::unexpected(make_error(
            ChunkStreamErrorCode::limit_exceeded,
            "serialized response head (" + std::to_string(serialized->size()) +
                " bytes) exceeds max_total_bytes (" +
                std::to_string(options.max_total_bytes) + ")",
            progress));
    }

    return std::move(*serialized);
}

Result<ChunkStreamSummary, ChunkStreamError> send_chunked_response_impl(
    ServerTransport& stream,
    ResponseHead head,
    void* producer_ctx,
    detail::ErasedProducerFn producer_fn,
    ChunkStreamOptions options) {
    StreamProgress progress;
    bool send_chunked_body = false;

    auto head_res = prepare_and_serialize_head(head, options, send_chunked_body, progress);
    if (!head_res.has_value()) {
        return std::unexpected(std::move(head_res.error()));
    }

    if (send_chunked_body && producer_fn == nullptr) {
        return std::unexpected(make_error(
            ChunkStreamErrorCode::invalid_producer,
            "chunk producer must not be empty when streaming a response body",
            progress));
    }

    const std::string& serialized_head = *head_res;
    const auto head_bytes = std::as_bytes(std::span<const char>(serialized_head.data(), serialized_head.size()));
    auto head_write = write_all(
        stream, head_bytes, "response head", options.max_zero_writes, progress, true);
    if (!head_write.has_value()) {
        return std::unexpected(std::move(head_write.error()));
    }
    progress.head_sent = true;

    if (!send_chunked_body) {
        ChunkStreamSummary summary;
        summary.head_bytes_sent = progress.head_bytes_sent;
        summary.wire_bytes_sent = progress.wire_bytes_sent;
        summary.body_suppressed = true;
        summary.trailers_sent = false;
        return summary;
    }

    ChunkEncoder encoder(options.chunk);
    std::size_t empty_chunks_seen = 0;

    for (;;) {
        ChunkResult next = producer_fn(producer_ctx);
        if (!next.has_value()) {
            const ProducerError& pe = next.error();
            std::string msg = "chunk producer failed";
            if (!pe.message.empty()) {
                msg += " (" + pe.message + ")";
            }
            msg += " after " + format_sent_summary(progress);
            ChunkStreamError err = make_error(
                ChunkStreamErrorCode::producer_failed, std::move(msg), progress);
            err.producer_error = pe;
            return std::unexpected(std::move(err));
        }

        if (!next->has_value()) {
            break;
        }

        const std::vector<std::byte>& payload = **next;
        if (payload.empty()) {
            auto noop_res = encoder.write_chunk(std::span<const std::byte>{});
            if (!noop_res.has_value()) {
                return std::unexpected(map_chunk_error(noop_res.error(), progress));
            }
            if (options.max_empty_chunks > 0 && empty_chunks_seen >= options.max_empty_chunks) {
                return std::unexpected(make_error(
                    ChunkStreamErrorCode::limit_exceeded,
                    "producer exceeded max_empty_chunks (" +
                        std::to_string(options.max_empty_chunks) + ") after " +
                        format_sent_summary(progress),
                    progress));
            }
            ++empty_chunks_seen;
            continue;
        }

        empty_chunks_seen = 0;
        auto encoded_res = encoder.write_chunk(std::span<const std::byte>(payload));
        if (!encoded_res.has_value()) {
            return std::unexpected(map_chunk_error(encoded_res.error(), progress));
        }
        progress.chunks_encoded = encoder.chunk_count();

        const std::vector<std::byte>& wire_chunk = *encoded_res;
        if (options.max_total_bytes > 0 &&
            wire_chunk.size() > options.max_total_bytes - progress.wire_bytes_sent) {
            return std::unexpected(make_error(
                ChunkStreamErrorCode::limit_exceeded,
                "next encoded chunk (" + std::to_string(wire_chunk.size()) +
                    " bytes) would exceed max_total_bytes (" +
                    std::to_string(options.max_total_bytes) + ") after " +
                    format_sent_summary(progress),
                progress));
        }

        const std::string phase = "chunk " + std::to_string(progress.chunks_encoded);
        auto chunk_write = write_all(
            stream,
            std::span<const std::byte>(wire_chunk),
            phase,
            options.max_zero_writes,
            progress,
            false);
        if (!chunk_write.has_value()) {
            return std::unexpected(std::move(chunk_write.error()));
        }

        ++progress.chunks_sent;
        progress.payload_bytes_sent += payload.size();
    }

    const bool has_trailers = !headers_empty(options.trailers);
    auto terminal_res = encoder.finish(std::move(options.trailers));
    if (!terminal_res.has_value()) {
        return std::unexpected(map_chunk_error(terminal_res.error(), progress));
    }

    const std::vector<std::byte>& terminal_bytes = *terminal_res;
    if (options.max_total_bytes > 0 &&
        terminal_bytes.size() > options.max_total_bytes - progress.wire_bytes_sent) {
        return std::unexpected(make_error(
            ChunkStreamErrorCode::limit_exceeded,
            "terminal chunk (" + std::to_string(terminal_bytes.size()) +
                " bytes) would exceed max_total_bytes (" +
                std::to_string(options.max_total_bytes) + ") after " +
                format_sent_summary(progress),
            progress));
    }

    auto term_write = write_all(
        stream,
        std::span<const std::byte>(terminal_bytes),
        "terminal chunk",
        options.max_zero_writes,
        progress,
        false);
    if (!term_write.has_value()) {
        return std::unexpected(std::move(term_write.error()));
    }

    ChunkStreamSummary summary;
    summary.head_bytes_sent = progress.head_bytes_sent;
    summary.payload_bytes_sent = progress.payload_bytes_sent;
    summary.wire_bytes_sent = progress.wire_bytes_sent;
    summary.chunks_sent = progress.chunks_sent;
    summary.body_suppressed = false;
    summary.trailers_sent = has_trailers;
    return summary;
}

} // namespace

std::string_view to_string(ChunkStreamErrorCode code) noexcept {
    switch (code) {
        case ChunkStreamErrorCode::invalid_producer: return "invalid_producer";
        case ChunkStreamErrorCode::invalid_head:     return "invalid_head";
        case ChunkStreamErrorCode::invalid_framing:  return "invalid_framing";
        case ChunkStreamErrorCode::invalid_trailers: return "invalid_trailers";
        case ChunkStreamErrorCode::head_too_large:   return "head_too_large";
        case ChunkStreamErrorCode::limit_exceeded:   return "limit_exceeded";
        case ChunkStreamErrorCode::producer_failed:  return "producer_failed";
        case ChunkStreamErrorCode::encoder_failed:   return "encoder_failed";
        case ChunkStreamErrorCode::write_failed:     return "write_failed";
        case ChunkStreamErrorCode::zero_write:       return "zero_write";
    }
    return "unknown";
}

namespace detail {

Result<ChunkStreamSummary, ChunkStreamError> send_chunked_response_erased(
    net::TcpStream& stream,
    ResponseHead head,
    void* producer_ctx,
    ErasedProducerFn producer_fn,
    ChunkStreamOptions options) {
    ServerTransport transport{stream};
    return send_chunked_response_impl(
        transport, std::move(head), producer_ctx, producer_fn, std::move(options));
}

} // namespace detail

Result<ChunkStreamSummary, ChunkStreamError> send_chunked_response(
    ServerTransport& stream,
    ResponseHead head,
    const ChunkProducer& producer,
    ChunkStreamOptions options) {
    if (!producer) {
        return send_chunked_response_impl(
            stream, std::move(head), nullptr, nullptr, std::move(options));
    }
    void* ctx = const_cast<void*>(static_cast<const void*>(std::addressof(producer)));
    return send_chunked_response_impl(
        stream,
        std::move(head),
        ctx,
        [](void* raw_ctx) -> ChunkResult {
            const auto* fn = static_cast<const ChunkProducer*>(static_cast<const void*>(raw_ctx));
            return (*fn)();
        },
        std::move(options));
}

Result<ChunkStreamSummary, ChunkStreamError> send_chunked_response(
    net::TcpStream& stream, ResponseHead head, const ChunkProducer& producer, ChunkStreamOptions options) {
    ServerTransport transport{stream};
    return send_chunked_response(transport,std::move(head),producer,std::move(options));
}

} // namespace cx::http
