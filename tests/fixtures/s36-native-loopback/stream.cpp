// SPDX-License-Identifier: Apache-2.0
#include <cx/net/native_loopback.hpp>

using cx::ByteBuffer;
using namespace cx::net;

static bool byte_at(const ByteBuffer& b,int i,unsigned int expected) noexcept {
    unsigned int value=256u;
    return b.try_read(i,value)&&value==expected;
}
static bool send_all(LoopbackStream& stream,const ByteBuffer& bytes) noexcept {
    SocketResult r;
    int offset=0;
    for(int attempt=0;attempt<64&&offset<bytes.size();++attempt) {
        SocketStatus status=stream.write(bytes,offset,100,r);
        if(status==SocketStatus::would_block)continue;
        if(status!=SocketStatus::ok||r.transferred==0u||
           r.transferred>static_cast<unsigned int>(bytes.size()-offset)||
           r.wait_calls!=1u||r.io_calls!=1u)return false;
        offset+=static_cast<int>(r.transferred);
    }
    return offset==bytes.size();
}
static bool read_exact(LoopbackStream& stream,ByteBuffer& chunk,
                       const unsigned char* expected,int size) noexcept {
    SocketResult r;
    int offset=0;
    for(int attempt=0;attempt<64&&offset<size;++attempt) {
        SocketStatus status=stream.read(chunk,100,r);
        if(status==SocketStatus::would_block)continue;
        if(status!=SocketStatus::ok||r.transferred==0u||
           r.transferred>static_cast<unsigned int>(size-offset)||
           r.transferred>static_cast<unsigned int>(chunk.capacity())||
           r.transferred!=static_cast<unsigned int>(chunk.size())||
           r.wait_calls!=1u||r.io_calls!=1u)return false;
        for(int i=0;i<chunk.size();++i)
            if(!byte_at(chunk,i,expected[offset+i]))return false;
        offset+=static_cast<int>(r.transferred);
    }
    return offset==size;
}
int main() {
    SocketResult r;
    LoopbackListener listener;
    LoopbackStream client,server;
    ByteBuffer out;
    if(!out.try_set_capacity(3)||!out.try_append(77u))return 1;
    if(client.read(out,0,r)!=SocketStatus::invalid_handle||r.io_calls||r.wait_calls||
       !byte_at(out,0,77u))return 2;
    if(listener.connect(client,0,r)!=SocketStatus::invalid_handle||r.io_calls)return 3;

    if(listener.open(r)!=SocketStatus::ok||!listener.valid()||!listener.port()||r.io_calls!=1u)return 4;
    const unsigned int port=listener.port();
    if(listener.open(r)!=SocketStatus::invalid_handle||r.io_calls||listener.port()!=port)return 5;
    LoopbackListener owned(static_cast<LoopbackListener&&>(listener));
    if(listener.valid()||listener.port()!=0u||!owned.valid()||owned.port()!=port)return 6;
    if(owned.connect(client,2001,r)!=SocketStatus::invalid_input||r.io_calls||client.valid())return 7;
    if(owned.accept(server,15,r)!=SocketStatus::timeout||r.native_error!=-110||
       server.valid()||r.io_calls!=1u)return 8;
    if(owned.connect(client,100,r)!=SocketStatus::ok||!client.valid()||r.io_calls!=1u)return 9;
    if(owned.accept(server,100,r)!=SocketStatus::ok||!server.valid()||r.io_calls!=1u)return 10;
    LoopbackStream moved(static_cast<LoopbackStream&&>(client));
    if(client.valid()||!moved.valid())return 11;
    if(client.close(r)!=SocketStatus::ok||r.close_calls)return 12;

    if(server.wait(0u,0,r)!=SocketStatus::invalid_input||r.wait_calls)return 13;
    if(server.wait(1u,0,r)!=SocketStatus::would_block||r.ready||r.wait_calls!=1u)return 14;
    if(server.read(out,15,r)!=SocketStatus::timeout||r.ready||r.wait_calls!=1u||r.io_calls||
       out.size()!=1||!byte_at(out,0,77u))return 15;
    if(server.read(out,100,r,true)!=SocketStatus::canceled||r.native_error!=-125||
       r.wait_calls!=1u||r.io_calls||out.size()!=1||!byte_at(out,0,77u))return 16;

    const unsigned char request[7]={65,0,66,67,68,69,70};
    ByteBuffer bytes;
    for(int i=0;i<7;++i)if(!bytes.try_append(request[i]))return 17;
    if(moved.write(bytes,-1,100,r)!=SocketStatus::invalid_input||r.wait_calls||r.io_calls)return 18;
    if(moved.write(bytes,bytes.size(),100,r)!=SocketStatus::ok||r.transferred||r.wait_calls||r.io_calls)return 19;
    if(!send_all(moved,bytes))return 20;
    if(server.wait(1u,100,r)!=SocketStatus::ok||r.ready!=1u||r.wait_calls!=1u)return 21;
    if(!read_exact(server,out,request,7))return 22;

    if(moved.shutdown_write(r)!=SocketStatus::ok||r.io_calls!=1u)return 23;
    if(moved.shutdown_write(r)!=SocketStatus::ok||r.io_calls)return 24;
    const int retained=out.size();
    unsigned int old=0;
    if(!out.try_read(0,old))return 25;
    if(server.read(out,100,r)!=SocketStatus::eof||r.transferred||r.io_calls!=1u||
       out.size()!=retained||!byte_at(out,0,old))return 26;
    if(moved.write(bytes,0,100,r)!=SocketStatus::invalid_handle||r.io_calls)return 27;

    const unsigned char response[4]={82,80,76,89};
    bytes.clear();
    for(int i=0;i<4;++i)if(!bytes.try_append(response[i]))return 28;
    if(!send_all(server,bytes)||!read_exact(moved,out,response,4))return 29;
    if(server.shutdown_write(r)!=SocketStatus::ok||r.io_calls!=1u)return 30;
    if(moved.read(out,100,r)!=SocketStatus::eof||r.transferred||r.io_calls!=1u)return 31;
    if(moved.close(r)!=SocketStatus::ok||r.close_calls!=1u||moved.valid())return 32;
    if(moved.close(r)!=SocketStatus::ok||r.close_calls)return 33;
    if(owned.close(r)!=SocketStatus::ok||r.close_calls!=1u||owned.valid()||owned.port())return 34;
    if(owned.close(r)!=SocketStatus::ok||r.close_calls)return 35;
    // server retains sole ownership and the real destructor closes it.
    return 42;
}
