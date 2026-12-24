// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/server.hpp>
#include <cx/http/tls_server.hpp>

#include <concepts>
#include <stop_token>

namespace cx::api {

// Runs synchronously with TLS on every accepted connection. The listener
// remains caller-owned. The context is copied into the connection service,
// sharing its TLS configuration until all workers have joined.
cx::Result<ServerReport, ServerError>
serve_tls(const http::TlsServerContext& context, net::Listener& listener,
          const http::Handler& handler, std::stop_token stop = {},
          ServerOptions options = {});

// Convenience adapter for wrappers which expose a callable handler() method.
template<class App>
cx::Result<ServerReport, ServerError>
serve_tls(const http::TlsServerContext& context, net::Listener& listener,
          App& app, std::stop_token stop = {}, ServerOptions options = {})
    requires requires(App& value) { { value.handler() } -> std::convertible_to<http::Handler>; }
{
    http::Handler handler = app.handler();
    return serve_tls(context, listener, handler, stop, options);
}

} // namespace cx::api
