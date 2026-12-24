// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "exchange.hpp"
namespace cx::http {
// Numeric loopback HTTP/1.1 targets only. This convenience API uses the
// ordinary request decoder and bounded read/write timeouts.
bool local_http_endpoint(const Url&) noexcept;
Result<Response,ExchangeError> request_local(const Url&,Request,ClientOptions={});
}
