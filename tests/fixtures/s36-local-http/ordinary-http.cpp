#include <cx/http/local_http_transport.hpp>
using namespace cx::http;
using namespace cx::net;
bool bytes(const char* text,cx::ByteBuffer& output){
    output.clear();for(int i=0;text[i]!=0;++i)if(!output.try_append(static_cast<unsigned char>(text[i])))return false;
    return true;
}
bool raw(const char* text,HttpWire& wire){
    wire.clear();for(int i=0;text[i]!=0;++i)if(!wire.try_append(static_cast<unsigned char>(text[i])))return false;
    return true;
}
int main(){
    LoopbackListener listener;LoopbackStream client,server;SocketResult socket;
    if(listener.open(socket)!=SocketStatus::ok||listener.port()==0u||
       listener.connect(client,1000,socket)!=SocketStatus::ok||
       listener.accept(server,1000,socket)!=SocketStatus::ok)return 1;
    HttpRequest request;request.method=HttpMethod::post;request.port=listener.port();
    if(!bytes("/echo",request.path)||!request.body.try_append(0u)||!request.body.try_append(42u)||
       !request.body.try_append(255u))return 2;
    HttpWire request_wire;
    if(serialize_request(request,request_wire)!=HttpStatus::ok)return 3;
    HttpIoResult sent,received;
    if(send_http_wire(client,request_wire,1000,sent,7)!=HttpStatus::ok||
       sent.bytes!=static_cast<unsigned int>(request_wire.size())||sent.io_calls<2u)return 4;
    HttpRequest actual;
    if(receive_http_request(server,1000,actual,received,11)!=HttpStatus::ok||
       actual.method!=HttpMethod::post||actual.port!=listener.port()||actual.path.size()!=5||actual.body.size()!=3||
       received.bytes!=static_cast<unsigned int>(request_wire.size())||received.parse.examined!=received.bytes||
       received.parse.header_fields!=3u||received.parse.body_bytes!=3u||
       received.parse.header_bytes+received.parse.body_bytes!=received.bytes||received.io_calls<2u)return 5;
    unsigned int value=0;
    if(!actual.body.try_read(0,value)||value!=0u||!actual.body.try_read(1,value)||value!=42u||
       !actual.body.try_read(2,value)||value!=255u)return 6;
    HttpResponse response;response.status=200;
    if(!response.body.try_replace(actual.body))return 7;
    HttpWire response_wire;
    if(serialize_response(response,response_wire)!=HttpStatus::ok||
       send_http_wire(server,response_wire,1000,sent,9)!=HttpStatus::ok)return 8;
    HttpResponse answer;
    if(receive_http_response(client,1000,answer,received,13)!=HttpStatus::ok||
       answer.status!=200||answer.body.size()!=3||received.bytes!=static_cast<unsigned int>(response_wire.size())||
       received.parse.examined!=received.bytes||received.parse.header_fields!=2u||
       received.parse.body_bytes!=3u||received.parse.header_bytes+received.parse.body_bytes!=received.bytes||
       !answer.body.try_read(1,value)||value!=42u)return 9;
    if(client.close(socket)!=SocketStatus::ok||server.close(socket)!=SocketStatus::ok)return 10;
    // Actual second owned local stream: intentionally stop one byte before
    // the declared body. EOF must not publish a partial request.
    if(listener.connect(client,1000,socket)!=SocketStatus::ok||listener.accept(server,1000,socket)!=SocketStatus::ok)return 11;
    HttpWire incomplete;
    for(int i=0;i<request_wire.size()-1;++i){
        if(!request_wire.try_read(i,value)||!incomplete.try_append(value))return 12;
    }
    if(send_http_wire(client,incomplete,1000,sent,8)!=HttpStatus::ok||
       client.shutdown_write(socket)!=SocketStatus::ok)return 13;
    if(receive_http_request(server,1000,actual,received,10)!=HttpStatus::incomplete||
       received.parse.status!=HttpStatus::incomplete||received.parse.body_bytes!=2u||
       received.parse.examined!=static_cast<unsigned int>(incomplete.size())||server.valid()||
       actual.body.size()!=3||!actual.body.try_read(2,value)||value!=255u)return 14;
    if(client.close(socket)!=SocketStatus::ok||listener.close(socket)!=SocketStatus::ok)return 15;
    // Pure controlled invalid framing cases; never contact another host.
    HttpWire bad;HttpParseResult parsed;
    if(!raw("GET /echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 65\r\nConnection: close\r\n\r\n",bad)||
       parse_request(bad,actual,parsed)!=HttpStatus::too_large||actual.body.size()!=3)return 16;
    if(!raw("GET /echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 0\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",bad)||
       parse_request(bad,actual,parsed)!=HttpStatus::malformed||actual.body.size()!=3)return 17;
    if(!raw("GET /echo HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n",bad)||
       parse_request(bad,actual,parsed)!=HttpStatus::unsupported||actual.body.size()!=3)return 18;
    if(serialize_request(actual,request_wire)!=HttpStatus::ok)return 19;
    return 42;
}
