// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_server.hpp>
#include <cx/http/http2_connection.hpp>
#include <cx/http/http2_message.hpp>
#include <cx/http/http2_response.hpp>
#include <cx/http/http2_response_length.hpp>
#include <algorithm>
#include <array>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <string_view>

namespace cx::http {
namespace {
ExchangeError error(ExchangeErrorCode code,std::string what) { return {code,std::move(what),0}; }
Result<void,ExchangeError> write_frame(ServerTransport& socket,const Http2Frame& frame,std::size_t max_frame) {
    auto wire=encode_http2_frame(frame,Http2FrameOptions{max_frame});
    if(!wire)return std::unexpected(error(ExchangeErrorCode::handler,"HTTP/2 frame serialization failed"));
    Bytes rest=*wire;
    while(!rest.empty()) {
        auto wrote=socket.write_some(rest);
        if(!wrote)return std::unexpected(ExchangeError{ExchangeErrorCode::write,wrote.error().operation,wrote.error().native_error});
        if(!*wrote || *wrote>rest.size())return std::unexpected(error(ExchangeErrorCode::write,"HTTP/2 empty write"));
        rest=rest.subspan(*wrote);
    }
    return {};
}
struct Incoming {
    std::vector<hpack::Field> fields;
    std::vector<std::byte> body;
    Headers trailers;
    bool header_received=false;
};
struct Outgoing {
    std::uint32_t id;
    Http2ResponseSendPlan plan;
    std::optional<Http2ResponseLength> length;
    std::unique_ptr<ResponseDelivery> completion;
};
}
Result<void,ExchangeError> serve_http2_connection(ServerTransport socket,const Handler& handler,ServerOptions options) {
    struct CloseGuard {
        ServerTransport& stream; bool closed=false;
        ~CloseGuard(){if(!closed)(void)stream.close();}
    } close_guard{socket};
    if(!handler || !options.read_chunk_bytes || !options.max_requests_per_connection ||
       !options.head.max_head_bytes || !options.max_response_bytes ||
       options.read_timeout.count()<0 || options.write_timeout.count()<0)
        return std::unexpected(error(ExchangeErrorCode::handler,"Invalid HTTP/2 server options"));
    if(options.cancellation.stop_requested())return {};
    if(options.read_timeout.count()) {
        auto status=socket.set_read_timeout(options.read_timeout);
        if(!status)return std::unexpected(ExchangeError{ExchangeErrorCode::read,status.error().operation,status.error().native_error});
    }
    if(options.write_timeout.count()) {
        auto status=socket.set_write_timeout(options.write_timeout);
        if(!status)return std::unexpected(ExchangeError{ExchangeErrorCode::write,status.error().operation,status.error().native_error});
    }
    std::array<std::byte,24> preface{};
    std::size_t received=0;
    while(received<preface.size()) {
        auto step=socket.read_some(MutableBytes(preface).subspan(received));
        if(!step)return std::unexpected(ExchangeError{ExchangeErrorCode::read,step.error().operation,step.error().native_error});
        if(step->count>preface.size()-received || (!step->count && !step->eof))
            return std::unexpected(error(ExchangeErrorCode::read,"Invalid HTTP/2 preface read"));
        received+=step->count;
        if(step->eof && received<preface.size())return std::unexpected(error(ExchangeErrorCode::early_eof,"HTTP/2 preface truncated"));
    }
    Http2ClientPrefaceDecoder preface_decoder;
    auto ready=preface_decoder.feed(preface);
    if(!ready || !*ready)return std::unexpected(error(ExchangeErrorCode::invalid_request,"HTTP/2 preface expected"));
    Http2ConnectionOptions connection_options;
    connection_options.max_active_streams=std::min<std::size_t>(options.max_requests_per_connection,32);
    connection_options.max_header_block_bytes=options.head.max_head_bytes;
    connection_options.max_header_list_bytes=options.head.max_head_bytes;
    connection_options.max_header_fields=options.head.max_fields;
    connection_options.max_body_bytes=options.body.max_decoded_bytes;
    connection_options.defer_receive_credit=true;
    Http2Connection connection(connection_options);
    Http2Settings settings;
    settings.max_concurrent_streams=static_cast<std::uint32_t>(connection_options.max_active_streams);
    settings.max_header_list_size=static_cast<std::uint32_t>(std::min<std::size_t>(options.head.max_head_bytes,UINT32_MAX));
    connection.send_settings(settings);
    Http2ResponseEncoder encoder;
    std::uint32_t table_size=4096;
    std::map<std::uint32_t,Incoming> requests;
    std::deque<Outgoing> responses;
    std::size_t handled=0,pending_bytes=0;
    auto flush_control=[&]() -> Result<void,ExchangeError> {
        for(const auto& frame:connection.take_outbound()) {
            auto sent=write_frame(socket,frame,connection.peer_settings().max_frame_size);
            if(!sent)return sent;
        }
        return {};
    };
    auto flush_responses=[&]() -> Result<void,ExchangeError> {
        for(auto it=responses.begin();it!=responses.end();) {
            auto& pending=*it;
            pending.plan.limit_frame_size(connection.peer_settings().max_frame_size);
            while(auto frame=pending.plan.next(connection.send_connection_window(),connection.send_stream_window(pending.id))) {
                const bool data=frame->type==0;
                if(pending.length){
                    if(data&&!pending.length->accept_payload(frame->payload.size()))
                        return std::unexpected(error(ExchangeErrorCode::handler,"HTTP/2 response exceeded declared Content-Length"));
                    if(pending.plan.done()&&!pending.length->finish())
                        return std::unexpected(error(ExchangeErrorCode::handler,"HTTP/2 response ended before declared Content-Length"));
                }
                auto wrote=write_frame(socket,*frame,connection.peer_settings().max_frame_size);
                if(!wrote)return wrote;
                if(data) {
                    auto advanced=connection.sent(pending.id,frame->payload.size(),pending.plan.done());
                    if(!advanced)return std::unexpected(error(ExchangeErrorCode::write,"HTTP/2 flow credit exhausted"));
                }
                if(!data && pending.plan.done()) {
                    auto advanced=connection.sent(pending.id,0,true);
                    if(!advanced)return std::unexpected(error(ExchangeErrorCode::write,"HTTP/2 stream close failed"));
                }
            }
            if(pending.plan.failure())
                return std::unexpected(error(ExchangeErrorCode::handler,"HTTP/2 stream producer failed or exceeded response budget"));
            if(pending.plan.done()) {
                pending.completion->complete();
                it=responses.erase(it);
            } else ++it;
        }
        return {};
    };
    if(auto flushed=flush_control();!flushed)return flushed;
    Http2FrameDecoder decoder(Http2FrameOptions{connection_options.max_frame_size});
    std::vector<std::byte> read_buffer(std::min<std::size_t>(options.read_chunk_bytes,65536));
    bool first_frame=true;
    for(;;) {
        if(options.cancellation.stop_requested() || (handled>=options.max_requests_per_connection && responses.empty())) {
            connection.graceful_shutdown();
            auto flushed=flush_control();if(!flushed)return flushed;
            break;
        }
        auto got=socket.read_some(read_buffer);
        if(!got)return std::unexpected(ExchangeError{ExchangeErrorCode::read,got.error().operation,got.error().native_error});
        if(got->count>read_buffer.size() || (!got->count&&!got->eof))
            return std::unexpected(error(ExchangeErrorCode::read,"HTTP/2 invalid transport read"));
        auto fed=decoder.feed(Bytes(read_buffer.data(),got->count),got->eof);
        if(!fed)return std::unexpected(error(ExchangeErrorCode::invalid_request,"Malformed HTTP/2 frame sequence"));
        while(decoder.has_frame()) {
            auto frame=decoder.take_frame();
            if(!frame)return std::unexpected(error(ExchangeErrorCode::invalid_request,"HTTP/2 frame unavailable"));
            if(first_frame && (frame->type!=4 || (frame->flags&1)))
                return std::unexpected(error(ExchangeErrorCode::invalid_request,"HTTP/2 client SETTINGS expected"));
            first_frame=false;
            auto incoming=connection.receive(*frame);
            if(!incoming) {
                connection.graceful_shutdown(1);
                (void)flush_control();
                return std::unexpected(error(ExchangeErrorCode::invalid_request,"HTTP/2 connection error"));
            }
            if(table_size!=connection.peer_settings().header_table_size) {
                table_size=connection.peer_settings().header_table_size;encoder.set_table_size(std::min<std::uint32_t>(table_size,4096));
            }
            for(auto& event:connection.take_events()) {
                if(event.type==Http2EventType::headers) {
                    auto& request=requests[event.stream_id];
                    if(!request.header_received) {
                        request.fields=std::move(event.headers);request.header_received=true;
                    }
                } else if (event.type == Http2EventType::trailers) {
                    auto found = requests.find(event.stream_id);
                    if (found == requests.end()) return std::unexpected(error(ExchangeErrorCode::invalid_request, "HTTP/2 trailer stream not found"));
                    for (const auto& field : event.headers) {
                        auto accepted = found->second.trailers.append(field.name, field.value);
                        if (!accepted) return std::unexpected(error(ExchangeErrorCode::limit, "HTTP/2 trailers exceed header limits"));
                    }
                } else if(event.type==Http2EventType::data) {
                    auto found=requests.find(event.stream_id);
                    if(found==requests.end() || event.data.size()>options.body.max_decoded_bytes-pending_bytes)
                        return std::unexpected(error(ExchangeErrorCode::limit,"HTTP/2 pending request body budget"));
                    found->second.body.insert(found->second.body.end(),event.data.begin(),event.data.end());
                    pending_bytes+=event.data.size();
                    auto credited=connection.consume(event.stream_id,event.flow_bytes);
                    if(!credited)return std::unexpected(error(ExchangeErrorCode::read,"HTTP/2 receive credit rejected"));
                } else if(event.type==Http2EventType::reset_stream) {
                    auto found=requests.find(event.stream_id);
                    if(found!=requests.end()){pending_bytes-=found->second.body.size();requests.erase(found);}
                    responses.erase(std::remove_if(responses.begin(),responses.end(),[&](const auto& p){return p.id==event.stream_id;}),responses.end());
                    connection.discard_stream(event.stream_id);
                } else if(event.type==Http2EventType::end_stream) {
                    auto found=requests.find(event.stream_id);
                    if(found==requests.end())return std::unexpected(error(ExchangeErrorCode::invalid_request,"HTTP/2 stream lacks request headers"));
                    auto input=std::move(found->second);pending_bytes-=input.body.size();requests.erase(found);
                    if(handled>=options.max_requests_per_connection) {
                        connection.graceful_shutdown();continue;
                    }
                    ++handled;
                    auto converted=request_from_http2(input.fields,input.body);
                    Response response;
                    std::string request_method;
                    if(!converted) { response.status=400;response.reason="Bad Request"; }
                    else {
                        converted->request.cancellation=options.cancellation;
                        request_method=converted->request.method;
                        converted->request.trailers=std::move(input.trailers);
                        try { response=handler(converted->request); }
                        catch(...) { response.status=500;response.reason="Internal Server Error"; }
                        if(converted->request.method=="HEAD") {
                            if(!response.headers.first("Content-Length")&&!response.stream)
                                (void)response.headers.set("Content-Length",std::to_string(response.body.size()));
                            response.body.clear();response.stream.reset();
                        }
                    }
                    if(response.websocket || response.body.size()>options.max_response_bytes) {
                        static_cast<void>(response.completion.cancel());
                        response=Response{};response.status=501;response.reason="Not Implemented";
                    }
                    if(response.status==204 || response.status==205 || response.status==304) { response.body.clear(); response.stream.reset(); }
                    auto completion=std::make_unique<ResponseDelivery>(response.completion);
                    auto length=Http2ResponseLength::create(response,request_method);
                    if(!length||(!response.stream&&!length->finish()))
                        return std::unexpected(error(ExchangeErrorCode::handler,"invalid HTTP/2 response Content-Length"));
                    std::optional<Http2ResponseLength> stream_length;
                    if(response.stream)stream_length.emplace(std::move(*length));
                    auto plan=encoder.plan(event.stream_id,response,connection.peer_settings().max_frame_size,options.max_response_bytes);
                    if(!plan)return std::unexpected(error(ExchangeErrorCode::handler,"HTTP/2 response encoding failed"));
                    if(responses.size()>=connection_options.max_active_streams)
                        return std::unexpected(error(ExchangeErrorCode::limit,"HTTP/2 pending response budget"));
                    responses.push_back({event.stream_id,std::move(*plan),std::move(stream_length),std::move(completion)});
                    if(handled>=options.max_requests_per_connection)connection.graceful_shutdown();
                }
            }
            if(auto flushed=flush_control();!flushed)return flushed;
            if(auto flushed=flush_responses();!flushed)return flushed;
            if(connection.closed())break;
        }
        if(connection.closed() || got->eof) {
            if(!responses.empty()||!requests.empty())return std::unexpected(error(ExchangeErrorCode::early_eof,"HTTP/2 connection closed with unfinished streams"));
            break;
        }
    }
    (void)socket.shutdown_write();(void)socket.close();
    close_guard.closed=true;
    return {};
}
Result<void,ExchangeError> serve_http2_connection(net::TcpStream socket,const Handler& handler,ServerOptions options) {
    return serve_http2_connection(ServerTransport{socket},handler,std::move(options));
}
} // namespace cx::http
