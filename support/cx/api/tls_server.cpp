// SPDX-License-Identifier: Apache-2.0
#include "tls_server.hpp"

#include <utility>

namespace cx::api {

cx::Result<ServerReport, ServerError>
serve_tls(const http::TlsServerContext& context, net::Listener& listener,
          const http::Handler& handler, std::stop_token stop,
          ServerOptions options) {
    options.connection_service = [context](net::TcpStream stream,
                                          const http::Handler& connection_handler,
                                          http::ServerOptions connection_options)
        -> Result<void, http::ExchangeError> {
        return context.serve(std::move(stream), connection_handler,
                             std::move(connection_options));
    };
    return serve(listener, handler, stop, std::move(options));
}

} // namespace cx::api
