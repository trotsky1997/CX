// SPDX-License-Identifier: Apache-2.0
#include <cstdint>
#include <expected>
#include <iostream>
#include <stdexcept>
#include <stop_token>
#include <utility>
#include <vector>
import cx.model.capnp.rpc;

namespace cp=cx::model::capnp;
namespace rpc=cx::model::capnp::rpc;
struct Number {
    std::uint32_t value{};
    static constexpr auto cx_capnp(){
        return cp::wire_schema({1,0},cp::scalar_field(0,0,cx::model::field<&Number::value>("value")));
    }
};
static void require(bool condition,const char* reason){
    if(!condition)throw std::runtime_error(reason);
}
int main(){
    constexpr std::uint64_t iface=7;
    rpc::ServiceRouter router(1);
    unsigned calls=0;
    std::stop_source* stop_during=nullptr;
    auto added=router.add<iface,1,Number,Number>([&](Number request,std::stop_token)->std::expected<Number,rpc::Error>{
        ++calls;
        if(stop_during)stop_during->request_stop();
        return Number{request.value+1};
    });
    require(bool(added),"typed public local route");
    auto request=[](std::uint16_t method,std::uint32_t value){
        auto encoded=cp::encode_model(Number{value});require(bool(encoded),"typed native request");
        return rpc::BatchCall{7,method,std::move(*encoded)};
    };
    auto results=[&] {
        std::vector<rpc::BatchCall> input;
        input.push_back(request(1,5));input.push_back(request(9,9));input.push_back(request(1,7));
        return rpc::call_batch(router,std::move(input));
    }();
    require(results&&results->size()==3&&calls==2&&(*results)[0]&&(*results)[2],"ordered independent outcomes");
    auto first=cp::decode_model<Number>((*results)[0]->bytes()),last=cp::decode_model<Number>((*results)[2]->bytes());
    require(first&&first->value==6&&last&&last->value==8,"actual native owning output values");
    require(!(*results)[1]&&(*results)[1].error().code==rpc::ErrorCode::unsupported_method,"per-request route error");
    std::vector<rpc::BatchCall> oversized;
    oversized.push_back(request(1,10));oversized.push_back(request(1,11));
    auto bounded=rpc::call_batch(router,std::move(oversized),{},1);
    require(!bounded&&bounded.error().code==rpc::ErrorCode::limit&&calls==2,"whole-batch budget before dispatch");
    std::stop_source stop;stop_during=&stop;
    std::vector<rpc::BatchCall> interrupted;
    interrupted.push_back(request(1,13));interrupted.push_back(request(1,14));interrupted.push_back(request(1,15));
    auto stopped=rpc::call_batch(router,std::move(interrupted),stop.get_token());
    stop_during=nullptr;
    require(stopped&&stopped->size()==3&&calls==3,"one real dispatch triggers stop");
    for(const auto& reply:*stopped)
      require(!reply&&reply.error().code==rpc::ErrorCode::cancelled,"cancelled result per position");
    require(first->value==6&&last->value==8,"earlier owned results survive later rejection");
    std::cout<<"PASS public cx.model.capnp.rpc owning batch module workflow\n"
             <<"Observed initial_calls=2 total_calls="<<calls<<" retained_values=6,8"
             <<" unknown_route=1 whole_batch_limit=1 cancelled_results="<<stopped->size()
             <<" callbacks_after_stop=0\n";
}
