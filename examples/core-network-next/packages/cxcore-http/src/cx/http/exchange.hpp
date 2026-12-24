// SPDX-License-Identifier: Apache-2.0
#pragma once
#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/url.hpp>
#include <cx/http/headers.hpp>
#include <cx/http/codec.hpp>
#include <cx/http/body.hpp>
#include <cx/net/tcp.hpp>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>
#endif
namespace cx::http {
struct Request {
    std::string method = "GET", target = "/", version = "HTTP/1.1";
    Headers headers;
    std::vector<std::byte> body;
};
struct Response {
    unsigned status = 200;
    std::string reason = "OK", version = "HTTP/1.1";
    Headers headers;
    std::vector<std::byte> body;
};
enum class ExchangeErrorCode { unsupported_tls, resolve, connect, write, read, head,
    body, early_eof, invalid_request, limit, accept, handler };
struct ExchangeError { ExchangeErrorCode code; std::string operation; int native_error = 0; };
struct ClientOptions {
    HeadOptions head;
    BodyOptions body;
    std::size_t max_request_bytes = 16u * 1024u * 1024u;
    std::size_t read_chunk_bytes = 8192;
};
struct ServerOptions {
    HeadOptions head;
    BodyOptions body;
    std::size_t max_response_bytes = 16u * 1024u * 1024u;
    std::size_t read_chunk_bytes = 8192;
};
using Handler = std::function<Response(const Request&)>;
Result<Response, ExchangeError> request(const Url&, Request request, ClientOptions = {});
Result<void, ExchangeError> serve_one(net::Listener&, const Handler&, ServerOptions = {});
} // namespace cx::http
