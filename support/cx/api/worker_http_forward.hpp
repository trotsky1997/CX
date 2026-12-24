// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/exchange.hpp>
#include <cx/net/endpoint.hpp>

namespace cx::api {

// Forward one buffered HTTP/1 request to a worker owned by the local
// supervisor. Only loopback endpoints are accepted.
cx::http::Response forward_worker_http(const cx::net::Endpoint& endpoint,
                                       const cx::http::Request& request,
                                       cx::http::ClientOptions options = {});

} // namespace cx::api
