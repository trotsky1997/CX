#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "local_http.hpp"
#include <cx/net/native_loopback.hpp>

namespace cx::http {
struct HttpIoResult {
    HttpStatus status=HttpStatus::incomplete;
    cx::net::SocketStatus socket_status=cx::net::SocketStatus::ok;
    int native_error=0,close_error=0;
    unsigned int bytes=0,calls=0,wait_calls=0,io_calls=0,close_calls=0;
    HttpParseResult parse;
};

namespace local_http_detail {
inline void observe(HttpIoResult& out,const cx::net::SocketResult& socket) noexcept {
    ++out.calls;out.socket_status=socket.status;out.native_error=socket.native_error;
    out.bytes+=socket.transferred;out.wait_calls+=socket.wait_calls;out.io_calls+=socket.io_calls;
}
inline HttpStatus stop(cx::net::LoopbackStream& stream,HttpIoResult& out,HttpStatus status) noexcept {
    cx::net::SocketResult closed;(void)stream.close(closed);
    out.close_calls+=closed.close_calls;out.close_error=closed.close_error;
    out.status=status;return status;
}
inline bool options(int timeout_ms,int maximum_chunk) noexcept{
    return timeout_ms>=0&&timeout_ms<=2000&&maximum_chunk>=1&&maximum_chunk<=64;
}
} // namespace local_http_detail

// Explicit live task-owned loopback only; no address/port lookup. A timeout,
// partial failure or malformed received frame closes this one-message stream.
// Every continued operation must advance at least one byte, hence at most
// 256 data calls; timeout is per actual call, bounded by the socket API.
[[nodiscard]] inline HttpStatus send_http_wire(cx::net::LoopbackStream& stream,const HttpWire& wire,
    int timeout_ms,HttpIoResult& out,int maximum_chunk=64) noexcept {
    using namespace local_http_detail;
    out=HttpIoResult{};
    if(!options(timeout_ms,maximum_chunk)||wire.size()==0){out.status=HttpStatus::malformed;return out.status;}
    int offset=0;
    while(offset<wire.size()){
        cx::ByteBuffer chunk;
        if(!wire.copy_chunk(offset,maximum_chunk,chunk)||chunk.size()==0)
            return stop(stream,out,HttpStatus::transport_error);
        int sent=0;
        while(sent<chunk.size()){
            cx::net::SocketResult socket;
            auto status=stream.write(chunk,sent,timeout_ms,socket);
            observe(out,socket);
            if(status!=cx::net::SocketStatus::ok||socket.transferred==0u||
               socket.transferred>static_cast<unsigned int>(chunk.size()-sent))
                return stop(stream,out,HttpStatus::transport_error);
            sent+=static_cast<int>(socket.transferred);
        }
        offset+=chunk.size();
    }
    out.status=HttpStatus::ok;return out.status;
}

namespace local_http_detail {
inline HttpStatus receive(cx::net::LoopbackStream& stream,HttpDecoder& decoder,int timeout_ms,
    HttpIoResult& out,int maximum_chunk) noexcept {
    out=HttpIoResult{};
    if(!options(timeout_ms,maximum_chunk)){out.status=HttpStatus::malformed;return out.status;}
    cx::ByteBuffer chunk;
    if(!chunk.try_set_capacity(maximum_chunk))return stop(stream,out,HttpStatus::transport_error);
    while(decoder.status()==HttpStatus::incomplete){
        cx::net::SocketResult socket;
        auto status=stream.read(chunk,timeout_ms,socket);observe(out,socket);
        if(status==cx::net::SocketStatus::eof){
            decoder.report(out.parse);return stop(stream,out,HttpStatus::incomplete);
        }
        if(status!=cx::net::SocketStatus::ok||socket.transferred==0u||
           socket.transferred!=static_cast<unsigned int>(chunk.size())){
            decoder.report(out.parse);return stop(stream,out,HttpStatus::transport_error);
        }
        HttpStatus parsed=decoder.feed(chunk);decoder.report(out.parse);
        if(parsed!=HttpStatus::ok&&parsed!=HttpStatus::incomplete)return stop(stream,out,parsed);
    }
    out.status=decoder.status();return out.status;
}
} // namespace local_http_detail

[[nodiscard]] inline HttpStatus receive_http_request(cx::net::LoopbackStream& stream,int timeout_ms,
    HttpRequest& output,HttpIoResult& out,int maximum_chunk=64) noexcept {
    HttpDecoder decoder(true);
    auto status=local_http_detail::receive(stream,decoder,timeout_ms,out,maximum_chunk);
    if(status==HttpStatus::ok)return decoder.take_request(output);
    return status;
}
[[nodiscard]] inline HttpStatus receive_http_response(cx::net::LoopbackStream& stream,int timeout_ms,
    HttpResponse& output,HttpIoResult& out,int maximum_chunk=64) noexcept {
    HttpDecoder decoder(false);
    auto status=local_http_detail::receive(stream,decoder,timeout_ms,out,maximum_chunk);
    if(status==HttpStatus::ok)return decoder.take_response(output);
    return status;
}
} // namespace cx::http
