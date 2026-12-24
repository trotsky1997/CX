// SPDX-License-Identifier: Apache-2.0
#pragma once
#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/url.hpp>
#include <cx/http/headers.hpp>
#include <cx/http/codec.hpp>
#include <cx/http/body.hpp>
#include <cx/http/chunk_stream.hpp>
#include <cx/net/tcp.hpp>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>
#endif
#include <cx/http/response_completion.hpp>
#include <cx/http/server_transport.hpp>
namespace cx::http {
struct Request {
    std::string method = "GET", target = "/", version = "HTTP/1.1";
    Headers headers;
    std::vector<std::byte> body;
    // Local service cancellation, never serialized as HTTP data.
    std::stop_token cancellation{};
    Headers trailers; // Trailing fields received after the request body.
};
struct ResponseStream {
    // The callback object is owned by the response. Return nullopt for EOF;
    // an empty vector is a bounded no-op, never the terminal chunk.
    ChunkProducer producer;
    ChunkOptions chunk{};
    Headers trailers{};
    std::size_t max_producer_calls = 65'537;

    // Supports move-only producer state while retaining Response's copyable
    // value interface. Copies share this producer state; it is consumed once,
    // not a replayable body cache.
    template<ChunkProducerLike Producer>
    static ResponseStream own(Producer producer) {
        auto owned = std::make_shared<Producer>(std::move(producer));
        ResponseStream result;
        result.producer = [owned = std::move(owned)]() -> ChunkResult {
            auto next = (*owned)();
            if (!next) return std::unexpected(detail::to_producer_error(next.error()));
            return std::move(*next);
        };
        return result;
    }
};
struct WebSocketUpgrade;
struct Response {
    unsigned status = 200;
    std::string reason = "OK", version = "HTTP/1.1";
    Headers headers;
    std::vector<std::byte> body;
    // Optional HTTP/1.1 chunked body, mutually exclusive with nonempty body.
    std::optional<ResponseStream> stream;
    // Optional response-owned, shared one-shot work. Appending this member keeps
    // existing aggregate initializers valid. Only complete delivery runs it.
    ResponseCompletion completion;
    // Owned upgrade work runs on this connection after the HTTP 101 response.
    std::shared_ptr<WebSocketUpgrade> websocket;
};
enum class ExchangeErrorCode { unsupported_tls, resolve, connect, write, read, head,
    body, early_eof, invalid_request, limit, accept, handler };
struct ExchangeError { ExchangeErrorCode code; std::string operation; int native_error = 0; };
struct ClientOptions {
    HeadOptions head;
    BodyOptions body;
    std::size_t max_request_bytes = 16u * 1024u * 1024u;
    std::size_t read_chunk_bytes = 8192;
    std::chrono::milliseconds read_timeout{0},write_timeout{0};
    std::stop_token cancellation{};
    // Return event-stream bodies as owned producers after receiving the response head.
    bool stream_event_responses = false;
};
enum class ServerProtocol { http1, http2_prior_knowledge };
struct ServerOptions {
    HeadOptions head;
    BodyOptions body;
    std::size_t max_response_bytes = 16u * 1024u * 1024u;
    std::size_t read_chunk_bytes = 8192;
    std::chrono::milliseconds read_timeout{0};
    std::chrono::milliseconds write_timeout{0};
    // A positive, finite request count. Responses are completed in request order;
    // the final permitted response closes the connection. One preserves the
    // original serve_one/serve_connection behavior.
    std::size_t max_requests_per_connection = 1;
    std::stop_token cancellation{};
    ServerProtocol protocol = ServerProtocol::http1;
};
using Handler = std::function<Response(const Request&)>;
Result<Response, ExchangeError> request(const Url&, Request request, ClientOptions = {});
Result<void, ExchangeError> serve_one(net::Listener&, const Handler&, ServerOptions = {});
Result<void, ExchangeError> serve_connection(net::TcpStream, const Handler&, ServerOptions = {});
// The borrowed transport remains caller-owned; this call closes its connection.
Result<void, ExchangeError> serve_connection(ServerTransport, const Handler&, ServerOptions = {});
} // namespace cx::http
