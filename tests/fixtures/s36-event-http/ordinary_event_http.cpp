#include <cx/async.hpp>
#include <cx/net/native_loopback.hpp>
#include <cx/http/local_http.hpp>

static bool load(cx::ByteBuffer& b,const char* s) {
    b.clear();
    for(int i=0;s[i];++i)if(!b.try_append(static_cast<unsigned>(static_cast<unsigned char>(s[i]))))return false;
    return true;
}
static bool same(const cx::ByteBuffer& a,const cx::ByteBuffer& b) {
    if(a.size()!=b.size())return false;
    for(int i=0;i<a.size();++i) {
        unsigned x=0,y=0;
        if(!a.try_read(i,x)||!b.try_read(i,y)||x!=y)return false;
    }
    return true;
}
static bool queue_work() {
    cx::EventLoop loop;
    using E=cx::EventStatus;
    if(!loop.try_set_capacity(4) || loop.capacity()!=4)return false;
    for(int round=0;round<8;++round) {
        cx::EventTicket first,removed,third,fourth,fifth;
        cx::ByteBuffer payload;
        if(!payload.try_append(static_cast<unsigned>(round)) || !payload.try_append(42))return false;
        if(loop.post(10,payload,first)!=E::ok || loop.post(11,payload,removed)!=E::ok ||
           loop.post(12,payload,third)!=E::ok || loop.post(13,payload,fourth)!=E::ok ||
           loop.pending()!=4 || loop.post(14,payload,fifth)!=E::full ||
           loop.cancel(removed)!=E::ok || loop.pending()!=3 ||
           loop.post(14,payload,fifth)!=E::ok || loop.pending()!=4)return false;
        cx::EventDelivery delivery;
        unsigned budget=0;
        if(loop.step(budget,delivery)!=E::budget_exhausted || loop.pending()!=4)return false;
        budget=4;
        int expected[4]{10,12,13,14};
        for(int i=0;i<4;++i) {
            unsigned value=0;
            if(loop.step(budget,delivery)!=E::ok || delivery.kind()!=expected[i] ||
               delivery.byte_size()!=2 || !delivery.try_read(0,value) ||
               value!=static_cast<unsigned>(round) || !delivery.try_read(1,value) || value!=42)return false;
        }
        if(budget!=0 || loop.pending()!=0)return false;
        budget=1;
        if(loop.step(budget,delivery)!=E::empty || budget!=1 || delivery.kind()!=14)return false;
    }
    if(loop.stop()!=0 || !loop.stopped())return false;
    cx::EventTicket refused;
    cx::ByteBuffer payload;
    if(loop.post(15,payload,refused)!=cx::EventStatus::stopped)return false;
    cx::EventLoopWork work;
    loop.observe(work);
    return work.post_attempts==49 && work.posted==40 && work.cancelled==8 &&
        work.backpressure==8 && work.dispatched==32 && work.budget_refusals==8 &&
        work.empty_steps==8 && work.stopped_refusals==1 && work.peak_pending==4 &&
        work.payload_bytes==144 && work.queue_steps==80;
}

using cx::net::LoopbackStream;
using cx::net::LoopbackListener;
using cx::net::SocketStatus;
using cx::net::SocketResult;
using cx::http::HttpWire;
using cx::http::HttpDecoder;
using cx::http::HttpStatus;
using cx::http::HttpRequest;
using cx::http::HttpResponse;
using cx::http::HttpMethod;
using cx::http::HttpParseResult;

static bool send_wire(LoopbackStream& stream,const HttpWire& wire,int fragment,unsigned& sent) {
    int offset=0;
    for(int attempt=0;attempt<64 && offset<wire.size();++attempt) {
        cx::ByteBuffer bytes;
        if(!wire.copy_chunk(offset,fragment,bytes) || bytes.size()<1 || bytes.size()>fragment)return false;
        int within=0;
        for(int tries=0;tries<64 && within<bytes.size();++tries) {
            SocketResult result{};
            if(stream.write(bytes,within,200,result)!=SocketStatus::ok ||
               result.transferred==0 || result.transferred>static_cast<unsigned>(bytes.size()-within) ||
               result.wait_calls!=1 || result.io_calls!=1)return false;
            sent+=result.transferred;
            within+=static_cast<int>(result.transferred);
        }
        if(within!=bytes.size())return false;
        offset+=within;
    }
    return offset==wire.size();
}

static bool receive_wire(LoopbackStream& stream,bool request,int fragment,int expected,
                         HttpRequest& message,HttpResponse& response,unsigned& received) {
    HttpDecoder decoder(request);
    cx::ByteBuffer chunk;
    if(!chunk.try_set_capacity(fragment))return false;
    int total=0;
    bool eof=false;
    for(int i=0;i<64;++i) {
        SocketResult data{};
        const SocketStatus status=stream.read(chunk,200,data);
        if(status==SocketStatus::eof) {
            if(data.transferred!=0 || data.wait_calls!=1 || data.io_calls!=1)return false;
            eof=true;break;
        }
        if(status!=SocketStatus::ok || data.transferred!=static_cast<unsigned>(chunk.size()) ||
           chunk.empty() || chunk.size()>fragment || data.wait_calls!=1 || data.io_calls!=1)return false;
        received+=data.transferred;
        total+=chunk.size();
        const HttpStatus parse=decoder.feed(chunk);
        if(parse!=HttpStatus::incomplete && parse!=HttpStatus::ok)return false;
    }
    if(!eof || total!=expected)return false;
    HttpParseResult proof{};
    decoder.report(proof);
    if(proof.status!=HttpStatus::ok || proof.examined!=expected ||
       proof.header_bytes+proof.body_bytes!=expected ||
       proof.header_fields!=(request?3:2))return false;
    return request?decoder.take_request(message)==HttpStatus::ok:decoder.take_response(response)==HttpStatus::ok;
}

static bool incomplete_preserves() {
    HttpRequest original{};
    original.method=HttpMethod::post;
    if(!load(original.path,"/local") || !load(original.body,"last"))return false;
    HttpWire wire;
    if(cx::http::serialize_request(original,wire)!=HttpStatus::ok)return false;
    HttpDecoder decoder(true);
    cx::ByteBuffer chunk;
    int at=0;
    while(at<wire.size()-1) {
        const int n=wire.size()-1-at;
        if(!wire.copy_chunk(at,n>13?13:n,chunk) || decoder.feed(chunk)!=HttpStatus::incomplete)return false;
        at+=chunk.size();
    }
    HttpRequest prior{};
    prior.method=HttpMethod::get;
    if(!load(prior.path,"/prior") || decoder.take_request(prior)!=HttpStatus::incomplete ||
       prior.method!=HttpMethod::get || !prior.body.empty())return false;
    if(!wire.copy_chunk(at,1,chunk) || decoder.feed(chunk)!=HttpStatus::ok ||
       decoder.take_request(prior)!=HttpStatus::ok || !same(prior.path,original.path) ||
       !same(prior.body,original.body))return false;
    if(!load(chunk,"x") || decoder.feed(chunk)!=HttpStatus::trailing_data ||
       decoder.take_request(prior)!=HttpStatus::trailing_data ||
       !same(prior.path,original.path) || !same(prior.body,original.body))return false;
    return true;
}

static bool network_work() {
    using E=cx::EventStatus;
    LoopbackListener listener;
    SocketResult result{};
    if(listener.open(result)!=SocketStatus::ok || !listener.valid() || listener.port()==0)return false;
    cx::EventLoop ready;
    if(!ready.try_set_capacity(1))return false;
    unsigned sent=0,received=0,expected_wire=0;
    for(int round=0;round<8;++round) {
        LoopbackStream client,server;
        if(listener.connect(client,200,result)!=SocketStatus::ok || !client.valid() ||
           listener.accept(server,200,result)!=SocketStatus::ok || !server.valid())return false;
        cx::EventTicket timeout_ticket,canceled_ticket,ready_ticket,full_ticket;
        if(ready.wait_and_post(server,1u,0,21,timeout_ticket,result)!=E::timeout ||
           result.status!=SocketStatus::would_block || result.wait_calls!=1 || timeout_ticket.valid() ||
           ready.wait_and_post(server,1u,200,22,canceled_ticket,result,true)!=E::canceled ||
           result.native_error!=-125 || result.wait_calls!=1 || canceled_ticket.valid())return false;
        cx::ByteBuffer sentinel;
        if(!load(sentinel,"keep") || server.read(sentinel,0,result)!=SocketStatus::would_block ||
           sentinel.size()!=4 || result.transferred!=0 || result.io_calls!=0)return false;

        HttpRequest request{};
        request.method=(round%2==0)?HttpMethod::get:HttpMethod::post;
        request.port=listener.port();
        if(!load(request.path,"/local"))return false;
        if(request.method==HttpMethod::post)
            for(int i=0;i<64;++i)if(!request.body.try_append(static_cast<unsigned>((round*11+i)&255)))return false;
        HttpWire wire;
        if(cx::http::serialize_request(request,wire)!=HttpStatus::ok)return false;
        expected_wire+=static_cast<unsigned>(wire.size());
        if(!send_wire(client,wire,13,sent) || client.shutdown_write(result)!=SocketStatus::ok)return false;
        if(ready.wait_and_post(server,1u,200,23,ready_ticket,result)!=E::ok || (result.ready&1u)==0 ||
           ready.pending()!=1 || !ready_ticket.valid())return false;
        result.native_error=777;
        if(ready.wait_and_post(server,1u,0,24,full_ticket,result)!=E::full ||
           result.native_error!=777 || full_ticket.valid())return false;
        cx::EventDelivery delivery;
        unsigned budget=1;
        unsigned mask=0;
        if(ready.step(budget,delivery)!=E::ok || budget!=0 || delivery.kind()!=23 ||
           delivery.byte_size()!=1 || !delivery.try_read(0,mask) || (mask&1u)==0)return false;

        HttpRequest parsed{};
        HttpResponse unused_response{};
        if(!receive_wire(server,true,13,wire.size(),parsed,unused_response,received) ||
           parsed.method!=request.method || parsed.port!=listener.port() ||
           !same(parsed.path,request.path) || !same(parsed.body,request.body))return false;

        HttpResponse answer{};
        answer.status=(round%2==0)?200:404;
        for(int i=0;i<64;++i)if(!answer.body.try_append(static_cast<unsigned>((round*13+i*5)&255)))return false;
        HttpWire reply;
        if(cx::http::serialize_response(answer,reply)!=HttpStatus::ok)return false;
        expected_wire+=static_cast<unsigned>(reply.size());
        if(!send_wire(server,reply,17,sent) || server.shutdown_write(result)!=SocketStatus::ok)return false;
        HttpRequest unused_request{};
        HttpResponse got{};
        if(!receive_wire(client,false,17,reply.size(),unused_request,got,received) ||
           got.status!=answer.status || !same(got.body,answer.body))return false;

        if(client.close(result)!=SocketStatus::ok || result.close_calls!=1 || client.valid() ||
           client.close(result)!=SocketStatus::ok || result.close_calls!=0 ||
           server.close(result)!=SocketStatus::ok || result.close_calls!=1 || server.valid() ||
           server.close(result)!=SocketStatus::ok || result.close_calls!=0)return false;
    }
    cx::EventLoopWork work{};
    ready.observe(work);
    if(work.post_attempts!=32 || work.waits!=24 || work.timeouts!=8 || work.pre_canceled!=8 ||
       work.ready_posts!=8 || work.posted!=8 || work.dispatched!=8 || work.backpressure!=8 ||
       work.queue_steps!=16 || work.payload_bytes!=16 || work.peak_pending!=1 ||
       ready.pending()!=0 || ready.stop()!=0)return false;
    if(listener.close(result)!=SocketStatus::ok || result.close_calls!=1 || listener.valid() || listener.port()!=0 ||
       listener.close(result)!=SocketStatus::ok || result.close_calls!=0)return false;
    return expected_wire>0 && sent==expected_wire && received==expected_wire;
}

int main() {
    if(!queue_work())return 1;
    if(!incomplete_preserves())return 2;
    if(!network_work())return 3;
    return 42;
}

