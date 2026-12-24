// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cx/http/http2_frame.hpp>
#include <cx/http/hpack.hpp>
#include <array>
#include <chrono>
#include <cstdlib>
#include <thread>

template<class T>void require(const T& value){if(!static_cast<bool>(value))std::abort();}
void write_all(cx::net::TcpStream& socket,cx::Bytes data){
    while(!data.empty()){auto step=socket.write_some(data);require(step&&*step&&*step<=data.size());data=data.subspan(*step);}
}
int main(){
    using namespace cx;
    api::App app;api::RouteSpec spec;spec.path="/hello";spec.operation_id="hello";
    require(app.add(std::move(spec),[](const api::RequestContext& context){
        require(context.request().version=="HTTP/2.0");
        require(context.request().trailers.first("x-test-trailer")=="complete");
        http::Response reply;reply.body={std::byte{'h'},std::byte{'i'}};
        require(reply.headers.set("Content-Type","text/plain"));return reply;
    }));
    auto server=net::listen(net::Endpoint::from_ipv4({std::byte{127},std::byte{},std::byte{},std::byte{1}},0));
    require(server);auto address=server->local_endpoint();require(address);
    auto client=net::connect(*address);require(client);auto accepted=server->accept();require(accepted);
    http::ServerOptions options; options.protocol=http::ServerProtocol::http2_prior_knowledge;
    options.read_timeout=options.write_timeout=std::chrono::seconds(3);
    require(client->set_read_timeout(options.read_timeout));
    require(client->set_write_timeout(options.write_timeout));
    Result<void,http::ExchangeError> served;auto handler=app.handler();
    std::thread worker([&]{served=http::serve_connection(std::move(*accepted),handler,options);});
    constexpr std::string_view preface=http::http2_client_preface;
    write_all(*client,std::as_bytes(std::span(preface.data(),preface.size())));
    http::Http2Frame settings;settings.type=4;auto settings_wire=http::encode_http2_frame(settings);require(settings_wire);
    write_all(*client,*settings_wire);
    http::hpack::Encoder encoder;encoder.use_huffman();
    const std::array<http::hpack::Field,4> fields{{{":method","GET"},{":path","/hello"},{":scheme","http"},{":authority","localhost"}}};
    auto encoded=encoder.encode(fields);require(encoded);
    http::Http2Frame header;header.type=1;header.stream_id=1;header.flags=4;
    for(auto b:*encoded)header.payload.push_back(static_cast<std::byte>(b));
    auto header_wire=http::encode_http2_frame(header);require(header_wire);write_all(*client,*header_wire);
    const std::array<http::hpack::Field,1> trailers{{{"x-test-trailer","complete"}}};
    auto trailer_frames=http::make_http2_trailers(1,trailers,encoder,16384);require(trailer_frames);
    for(auto& frame:*trailer_frames){auto wire=http::encode_http2_frame(frame);require(wire);write_all(*client,*wire);}
    http::Http2FrameDecoder decoder;http::hpack::Decoder response_headers;
    bool status=false,eof=false,final=false;std::vector<std::byte> body;
    while(!eof){
        std::array<std::byte,1024> data{};auto got=client->read_some(data);require(got);
        eof=got->eof;require(decoder.feed(Bytes(data.data(),got->count),eof));
        while(decoder.has_frame()){
            auto frame=decoder.take_frame();require(frame);
            if(frame->type==1&&frame->stream_id==1){
                http::hpack::Block compressed;for(auto b:frame->payload)compressed.push_back(std::to_integer<std::uint8_t>(b));
                auto result=response_headers.decode(compressed);require(result);
                for(const auto& field:*result)if(field.name==":status"&&field.value=="200")status=true;
            }else if(frame->type==0&&frame->stream_id==1){
                body.insert(body.end(),frame->payload.begin(),frame->payload.end());final=(frame->flags&1)!=0;
            }
        }
    }
    worker.join();require(served&&status&&final&&body.size()==2&&body[0]==std::byte{'h'}&&body[1]==std::byte{'i'});
}
