// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/exchange.hpp>
#include <cx/net/tcp.hpp>

#include <chrono>
#include <cstddef>
#include <concepts>
#include <functional>
#include <stop_token>

namespace cx::api {

// HTTP/1.1 persistent connections use the request limit configured in connection.
// Handlers must return cooperatively for shutdown to drain. Socket read/write idle timeouts bound stalled I/O during that drain.
struct ServerOptions {
    std::size_t max_accepted = 1024;
    std::size_t max_in_flight = 16;
    std::chrono::milliseconds accept_poll_interval{100};
    http::ServerOptions connection=[] {
        http::ServerOptions options;
        options.read_timeout=std::chrono::seconds(5);
        options.write_timeout=std::chrono::seconds(5);
        return options;
    }();
    // Optional per-connection transport, e.g. a TLS service using the same worker pool.
    std::function<cx::Result<void,http::ExchangeError>(net::TcpStream, const http::Handler&, http::ServerOptions)> connection_service;
};

struct ServerReport {
    std::size_t accepted = 0;
    std::size_t succeeded = 0;
    std::size_t errors = 0;
    bool stopped = false;
};

enum class ServerErrorCode { invalid_options, accept, worker_start };
struct ServerError {
    ServerErrorCode code;
    net::NetError network{};
};

// Runs synchronously on the caller. The listener remains caller-owned and is
// never closed by serve. A stop request ends accepting; active workers are
// joined before return. max_accepted bounds total accepted connections and
// max_in_flight bounds active worker threads.
cx::Result<ServerReport, ServerError>
serve(net::Listener& listener, const http::Handler& handler,
      std::stop_token stop = {}, ServerOptions options = {});

// Convenience adapter for wrappers which expose a callable handler() method.
template<class App>
cx::Result<ServerReport, ServerError>
serve(net::Listener& listener, App& app, std::stop_token stop = {},
      ServerOptions options = {})
    requires requires(App& value) { { value.handler() } -> std::convertible_to<http::Handler>; }
{
    http::Handler handler = app.handler();
    return serve(listener, handler, stop, options);
}

} // namespace cx::api
