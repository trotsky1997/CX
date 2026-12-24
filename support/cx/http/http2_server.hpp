// SPDX-License-Identifier: Apache-2.0
#pragma once
#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/exchange.hpp>
#endif
namespace cx::http {
// Cleartext HTTP/2 prior knowledge. The listener and TLS selection remain
// separate from this connection entry point.
Result<void,ExchangeError> serve_http2_connection(net::TcpStream, const Handler&, ServerOptions = {});
Result<void,ExchangeError> serve_http2_connection(ServerTransport, const Handler&, ServerOptions = {});
}
