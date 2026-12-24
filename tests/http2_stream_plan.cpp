#include <cx/http/http2_response.hpp>
#include <cx/http/http2_trailers.hpp>
#include <cassert>
using namespace cx::http;
int main() {
    Http2ResponseEncoder encoder;
    Response reply;
    int calls=0;
    reply.stream=ResponseStream::own([&]()->ChunkResult {
        ++calls;
        if(calls==1)return std::optional<std::vector<std::byte>>{{std::byte{1},std::byte{2},std::byte{3}}};
        if(calls==2)return std::optional<std::vector<std::byte>>{{std::byte{4}}};
        return std::optional<std::vector<std::byte>>{};
    });
    (void)reply.stream->trailers.set("x-end","yes");
    auto result=encoder.plan(1,reply,16,8);assert(result);
    auto& plan=*result;
    auto first=plan.next(0,0);assert(first && first->type==1 && !(first->flags&1));
    while(first && !(first->flags&4))first=plan.next(0,0);
    assert(!plan.next(0,0) && !plan.done() && calls==1);
    auto a=plan.next(2,2);assert(a && a->type==0 && a->payload.size()==2);
    auto b=plan.next(2,2);assert(b && b->payload.size()==1);
    auto c=plan.next(2,2);assert(c && c->payload.size()==1);
    auto trailer=plan.next(0,0);assert(trailer && trailer->type==1 && (trailer->flags&1));
    while(!plan.done()){auto frame=plan.next(0,0);assert(frame);}
    assert(plan.body_bytes_sent()==4 && !plan.failure() && calls==3);
    Response over;over.stream=ResponseStream::own([]()->ChunkResult{
        return std::optional<std::vector<std::byte>>{{std::byte{0},std::byte{1}}};
    });
    auto limited=encoder.plan(3,over,16384,1);assert(limited);
    assert(limited->next(0,0));assert(!limited->next(5,5) && limited->failure());
}
