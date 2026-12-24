#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#include "cx/http/chunk.hpp"
#include "cx/http/codec.hpp"
#include "cx/http/headers.hpp"
#include "cx/net/tcp.hpp"
#endif

#include <cx/http/server_transport.hpp>
#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::http {

struct ProducerError {
    std::string message;
    int code = 0;
};

using ChunkResult = Result<std::optional<std::vector<std::byte>>, ProducerError>;
using ChunkProducer = std::function<ChunkResult()>;

struct ChunkStreamOptions {
    HeadOptions head{};
    ChunkOptions chunk{};
    Headers trailers{};
    bool head_request = false;
    std::size_t max_total_bytes = 0;
    std::size_t max_zero_writes = 0;
    std::size_t max_empty_chunks = 65'536;
};

struct ChunkStreamSummary {
    std::size_t head_bytes_sent = 0;
    std::size_t payload_bytes_sent = 0;
    std::size_t wire_bytes_sent = 0;
    std::size_t chunks_sent = 0;
    bool body_suppressed = false;
    bool trailers_sent = false;
};

enum class ChunkStreamErrorCode {
    invalid_producer,
    invalid_head,
    invalid_framing,
    invalid_trailers,
    head_too_large,
    limit_exceeded,
    producer_failed,
    encoder_failed,
    write_failed,
    zero_write,
};

struct ChunkStreamError {
    ChunkStreamErrorCode code = ChunkStreamErrorCode::write_failed;
    std::string message;
    std::size_t head_bytes_sent = 0;
    std::size_t payload_bytes_sent = 0;
    std::size_t wire_bytes_sent = 0;
    std::size_t chunks_encoded = 0;
    std::size_t chunks_sent = 0;
    bool head_sent = false;
    std::optional<ProtocolErrorCode> protocol_error{};
    std::optional<ChunkError> chunk_error{};
    std::optional<ProducerError> producer_error{};
    int native_error = 0;
};

std::string_view to_string(ChunkStreamErrorCode code) noexcept;

namespace detail {

template <typename R>
concept ProducerResultLike = requires(R& r) {
    { static_cast<bool>(r) } -> std::same_as<bool>;
    { r.has_value() } -> std::same_as<bool>;
    { *r };
    { r.error() };
} && std::same_as<std::remove_cvref_t<decltype(*std::declval<R&>())>,
                  std::optional<std::vector<std::byte>>>;

template <typename Err>
ProducerError to_producer_error(const Err& err) {
    if constexpr (std::same_as<std::remove_cvref_t<Err>, ProducerError>) {
        return err;
    } else if constexpr (std::convertible_to<const Err&, std::string_view>) {
        return ProducerError{std::string(std::string_view(err)), 0};
    } else if constexpr (std::convertible_to<const Err&, std::string>) {
        return ProducerError{std::string(err), 0};
    } else if constexpr (requires { err.message; }) {
        int code_val = 0;
        if constexpr (requires { err.code; }) {
            using CodeT = std::remove_cvref_t<decltype(err.code)>;
            if constexpr (std::is_integral_v<CodeT> || std::is_enum_v<CodeT>) {
                code_val = static_cast<int>(err.code);
            }
        }
        return ProducerError{std::string(err.message), code_val};
    } else if constexpr (requires { to_string(err); }) {
        return ProducerError{std::string(to_string(err)), 0};
    } else if constexpr (requires { err.code; to_string(err.code); }) {
        int code_val = 0;
        using CodeT = std::remove_cvref_t<decltype(err.code)>;
        if constexpr (std::is_integral_v<CodeT> || std::is_enum_v<CodeT>) {
            code_val = static_cast<int>(err.code);
        }
        return ProducerError{std::string(to_string(err.code)), code_val};
    } else if constexpr (std::is_integral_v<Err> || std::is_enum_v<Err>) {
        return ProducerError{"producer failed", static_cast<int>(err)};
    } else {
        return ProducerError{"producer failed", 0};
    }
}

using ErasedProducerFn = ChunkResult (*)(void* ctx);

Result<ChunkStreamSummary, ChunkStreamError> send_chunked_response_erased(
    net::TcpStream& stream,
    ResponseHead head,
    void* producer_ctx,
    ErasedProducerFn producer_fn,
    ChunkStreamOptions options);

} // namespace detail

template <typename Fn>
concept ChunkProducerLike = requires(Fn& fn) {
    { fn() } -> detail::ProducerResultLike;
};

/// Synchronously serializes and streams an HTTP/1.1 chunked response over a
/// blocking TcpStream without buffering the full body in memory.
///
/// The caller retains ownership and lifetime responsibility for both `stream`
/// and `producer`; no background threads or TLS state are created.
Result<ChunkStreamSummary, ChunkStreamError> send_chunked_response(
    net::TcpStream& stream,
    ResponseHead head,
    const ChunkProducer& producer,
    ChunkStreamOptions options = {});
Result<ChunkStreamSummary, ChunkStreamError> send_chunked_response(
    ServerTransport& stream, ResponseHead head,
    const ChunkProducer& producer, ChunkStreamOptions options = {});

template <ChunkProducerLike Producer>
    requires(!std::same_as<std::remove_cvref_t<Producer>, ChunkProducer>)
Result<ChunkStreamSummary, ChunkStreamError> send_chunked_response(
    net::TcpStream& stream,
    ResponseHead head,
    Producer&& producer,
    ChunkStreamOptions options = {}) {
    using ProducerT = std::remove_reference_t<Producer>;
    void* ctx = const_cast<void*>(static_cast<const void*>(std::addressof(producer)));
    return detail::send_chunked_response_erased(
        stream,
        std::move(head),
        ctx,
        [](void* raw_ctx) -> ChunkResult {
            auto* fn = const_cast<ProducerT*>(
                static_cast<const ProducerT*>(static_cast<const void*>(raw_ctx)));
            auto res = (*fn)();
            if (!res.has_value()) {
                return std::unexpected(detail::to_producer_error(res.error()));
            }
            return std::move(*res);
        },
        std::move(options));
}

} // namespace cx::http
