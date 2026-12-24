// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc.hpp>
#include <cassert>

namespace cp=cx::model::capnp;
namespace rpc=cp::rpc;
namespace {
struct Request {
    std::uint32_t value=0;
    static constexpr auto cx_capnp(){return cp::wire_schema(cp::impl::StructLayout{1,0},
        cp::scalar_field<&Request::value>(0,0,cx::model::field<&Request::value>("value")));}
};
struct Response {
    std::uint32_t value=0;
    static constexpr auto cx_capnp(){return cp::wire_schema(cp::impl::StructLayout{1,0},
        cp::scalar_field<&Response::value>(0,0,cx::model::field<&Response::value>("value")));}
};
class Malformed final:public rpc::Capability {
    std::expected<cx::Buffer,rpc::Error> call(std::uint64_t,std::uint16_t,cx::Bytes,std::stop_token)override{return cx::Buffer{};}
};
}
int main(){
    rpc::CapabilityTable table(4);int calls=0;
    auto registered=rpc::register_service(table,rpc::make_service_method<7,2,Request,Response>(
        [&](Request request,std::stop_token)->std::expected<Response,rpc::Error>{++calls;return Response{request.value+1};}));
    assert(registered);rpc::LocalRpcSession::Limits limits;limits.max_pending=1;
    rpc::LocalRpcSession session(table,limits);rpc::TypedLocalClient<Request,Response> client(session,*registered);
    *registered=rpc::CapabilityRef{};
    auto call=client.submit(7,2,Request{41});assert(call);
    assert(!call->consume());assert(session.pump()==1);
    auto reply=call->consume();assert(reply&&reply->value==42&&calls==1&&!call->consume());
    auto wrong=client.submit(7,3,Request{});assert(wrong);assert(session.pump()==1);assert(!wrong->consume()&&calls==1);
    auto cancelled=client.submit(7,2,Request{});assert(cancelled&&cancelled->cancel());assert(session.pending()==0&&!cancelled->consume());
    {
        auto abandoned=client.submit(7,2,Request{});assert(abandoned);assert(session.pump()==1&&calls==2);
        auto owner=std::move(*abandoned);assert(!abandoned->consume());
    }
    // Discarding a fulfilled typed call releases the sole response slot.
    auto next=client.submit(7,2,Request{});assert(next&&next->cancel());
    auto malformed=rpc::register_service(table,std::make_shared<Malformed>());assert(malformed);
    rpc::TypedLocalClient<Request,Response> bad(session,*malformed);
    auto bad_call=bad.submit(7,2,Request{});assert(bad_call);assert(session.pump()==1);assert(!bad_call->consume());
    session.close();auto closed=client.submit(7,2,Request{});assert(!closed&&closed.error().code==rpc::ErrorCode::closed);
}
