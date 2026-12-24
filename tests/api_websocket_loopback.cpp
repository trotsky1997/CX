// SPDX-License-Identifier: Apache-2.0
#include <cx/api/websocket.hpp>
#include <cx/http/codec.hpp>
#include <cx/net/tcp.hpp>
#include <array>
#include <chrono>
#include <cstdlib>
#include <span>
#include <thread>

namespace {
template<class T> void require(const T& value) { if(!static_cast<bool>(value))std::abort(); }
void write_all(cx::net::TcpStream& socket,cx::Bytes data) {
    while(!data.empty()) {
        auto count=socket.write_some(data);
        require(count && *count && *count<=data.size());
        data=data.subspan(*count);
    }
}
}
int main() {
    using namespace cx;
    using namespace cx::api;
    App app;
    RouteSpec route; route.path="/room/{name}"; route.operation_id="roomSocket";
    route.parameters.push_back({"name",ParameterLocation::path,true,{},"Room"});
    http::WebSocketHandshakeOptions handshake_options;
    handshake_options.supported_subprotocols = {"chat.v2", "chat.v1"};
    handshake_options.select_first_supported = true;
    bool reached=false;
    require(add_websocket_route(app,std::move(route),[&](const RequestContext& context,http::WebSocketSession& ws)->Result<void,http::ExchangeError>{
        require(context.path_param("name")=="demo");
        require(ws.subprotocol() == "chat.v2");
        auto event=ws.receive(); require(event && event->kind==http::WebSocketEventKind::text);
        require(ws.send_text("received"));
        require(ws.close_and_wait(1000, "bye"));
        require(ws.close_sent() && ws.close_received());
        reached=true;return {};
    }, std::move(handshake_options)));
    auto listener=net::listen(net::Endpoint::from_ipv4({std::byte{127},std::byte{},std::byte{},std::byte{1}},0));
    require(listener);
    auto address=listener->local_endpoint();require(address);
    auto client=net::connect(*address);require(client);
    auto accepted=listener->accept();require(accepted);
    http::ServerOptions options;
    options.read_timeout=options.write_timeout=std::chrono::seconds(3);
    require(client->set_read_timeout(options.read_timeout));
    require(client->set_write_timeout(options.write_timeout));
    Result<void,http::ExchangeError> served;
    auto handler=app.handler();
    std::thread server([&]{served=http::serve_connection(std::move(*accepted),handler,options);});
    constexpr std::string_view handshake="GET /room/demo HTTP/1.1\r\nHost: localhost\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Protocol: chat.v1, chat.v2\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n";
    write_all(*client,std::as_bytes(std::span(handshake.data(),handshake.size())));
    constexpr std::string_view message="hello";
    auto frame=http::websocket_encode_frame(http::WebSocketEndpoint::client,http::WebSocketOpcode::text,true,
        std::as_bytes(std::span(message.data(),message.size())),{{1,2,3,4}});
    require(frame);write_all(*client,*frame);
    const std::array<std::byte,2> close_payload{std::byte{3},std::byte{232}};
    auto close=http::websocket_encode_frame(http::WebSocketEndpoint::client,http::WebSocketOpcode::close,true,close_payload,{{5,6,7,8}});
    require(close);write_all(*client,*close);
    std::vector<std::byte> wire;
    for(;;) {
        std::array<std::byte,512> buffer{};
        auto read=client->read_some(buffer);require(read);
        wire.insert(wire.end(),buffer.begin(),buffer.begin()+read->count);
        if(read->eof)break;
    }
    server.join();require(served && reached);
    auto head=http::parse_response_head(wire);require(head && head->has_value());
    require((*head)->status==101 && (*head)->headers.first("Upgrade")=="websocket");
    require((*head)->headers.first("Sec-WebSocket-Protocol") == "chat.v2");
    http::WebSocketDecoder decoder(http::WebSocketEndpoint::client);
    auto events=decoder.feed(Bytes(wire).subspan((*head)->consumed),true);
    require(events && events->events.size()==2);
    require(events->events[0].kind==http::WebSocketEventKind::text);
    require(events->events[1].kind==http::WebSocketEventKind::close);
}
