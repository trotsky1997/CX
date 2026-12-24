#include <cx/api.hpp>
#include <cx/net/tcp.hpp>
#include <iostream>

int main() {
    using namespace cx;
    api::App app;
    api::RouteSpec route; route.path="/echo"; route.operation_id="echoSocket";
    auto registered=api::add_websocket_route(app,std::move(route),
        [](const api::RequestContext&,http::WebSocketSession& socket)->Result<void,http::ExchangeError>{
            for(;;) {
                auto event=socket.receive();
                if(!event)return std::unexpected(event.error());
                if(event->kind==http::WebSocketEventKind::close)return {};
                if(event->kind==http::WebSocketEventKind::text) {
                    std::string_view text(reinterpret_cast<const char*>(event->payload.data()),event->payload.size());
                    if(auto sent=socket.send_text(text);!sent)return sent;
                } else if(event->kind==http::WebSocketEventKind::binary) {
                    if(auto sent=socket.send_binary(event->payload);!sent)return sent;
                }
            }
        });
    if(!registered)return 1;
    auto listener=net::listen(net::Endpoint::from_ipv4({std::byte{127},std::byte{},std::byte{},std::byte{1}},8080));
    if(!listener)return 2;
    std::cout<<"WebSocket listening on ws://127.0.0.1:8080/echo\n";
    auto report=api::serve(*listener,app);
    return report?0:3;
}
