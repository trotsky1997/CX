// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_http_proxy.hpp>

namespace cx::api {
cx::Result<ServerReport, ServerError>
serve_worker_http_proxy(net::Listener& listener, WorkerEndpointPool& pool,
                        std::stop_token stop, ServerOptions server,
                        http::ClientOptions upstream) {
    if (upstream.read_timeout.count() == 0) upstream.read_timeout = server.connection.read_timeout;
    if (upstream.write_timeout.count() == 0) upstream.write_timeout = server.connection.write_timeout;
    const http::Handler forward = [&](const http::Request& request) {
        const auto selected = pool.acquire_next();
        if (!selected) {
            http::Response response;
            response.status = 503;
            response.reason = "Service Unavailable";
            return response;
        }
        return forward_worker_http(selected->endpoint, request, upstream);
    };
    return serve(listener, forward, stop, std::move(server));
}
}
