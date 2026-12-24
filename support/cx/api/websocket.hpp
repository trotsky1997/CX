// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/api/app.hpp>
#include <cx/http/websocket_session.hpp>
#include <functional>
#include <utility>

namespace cx::api {
using WebSocketRouteHandler=std::function<cx::Result<void,http::ExchangeError>(const RequestContext&,http::WebSocketSession&)>;
inline std::expected<void,AppError> add_websocket_route(App& app,RouteSpec spec,WebSocketRouteHandler handler,
        http::WebSocketHandshakeOptions handshake={},http::WebSocketLimits limits={}) {
    if(!handler) return std::unexpected(AppError{AppErrorCode::empty_handler,"Empty WebSocket handler",{}});
    if(spec.method!="GET" || spec.request_body)
        return std::unexpected(AppError{AppErrorCode::invalid_metadata,"WebSocket upgrade requires a GET route without a request body",{}});
    bool documented=false;
    for(const auto& response:spec.responses) if(response.status==101) documented=true;
    if(!documented) spec.responses.push_back({101,"Switching Protocols",{}, {}, {}});
    return app.add(std::move(spec),[handler=std::move(handler),handshake=std::move(handshake),limits](const RequestContext& context) {
        return http::websocket_response(context.request(),[handler,&context](http::WebSocketSession& session) {
            return handler(context,session);
        },handshake,limits);
    });
}
} // namespace cx::api
