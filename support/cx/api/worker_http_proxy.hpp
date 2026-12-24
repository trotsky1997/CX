// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/api/server.hpp>
#include <cx/api/worker_endpoint_pool.hpp>
#include <cx/api/worker_http_forward.hpp>

namespace cx::api {

// Serves HTTP/1 at the already-owned listener. Every request selects a ready
// local worker from the pool. Empty pools yield a 503 response.
cx::Result<ServerReport, ServerError>
serve_worker_http_proxy(net::Listener& listener, WorkerEndpointPool& pool,
                        std::stop_token stop = {}, ServerOptions server = {},
                        http::ClientOptions upstream = {});
}
