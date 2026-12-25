// SPDX-License-Identifier: Apache-2.0
#include "generated_router.hpp"
#include <cassert>
#include <iostream>
#include <stop_token>

namespace rpc=cx::model::capnp::rpc;
namespace wire=cx::model::capnp;
using Api=sample::api::Greeter;
int main() {
    auto router=Api::make_router();
    assert(router&&router->capacity()==2);
    unsigned greeting_calls=0,sum_calls=0;
    assert(Api::add_greet(*router,[&](Api::greet_Request request,std::stop_token)
        ->std::expected<Api::greet_Results,rpc::Error>{
        ++greeting_calls;return Api::greet_Results{"hello "+request.name};
    }));
    assert(Api::add_sum(*router,[&](Api::sum_Request request,std::stop_token)
        ->std::expected<Api::sum_Results,rpc::Error>{
        ++sum_calls;return Api::sum_Results{request.a+request.b};
    }));
    rpc::CapabilityTable table(1);
    auto capability=rpc::register_service(table,router);assert(capability);
    rpc::LocalDispatcher dispatcher(table);
    auto greeting=wire::encode_model(Api::greet_Request{"Ada"}), sum=wire::encode_model(Api::sum_Request{17,25});
    assert(greeting&&sum);
    auto first=capability->call(dispatcher,Api::interface_id,Api::greet_ordinal,greeting->bytes());
    auto second=capability->call(dispatcher,Api::interface_id,Api::sum_ordinal,sum->bytes());
    assert(first&&second);
    auto text=wire::decode_model<Api::greet_Results>(first->bytes());
    auto number=wire::decode_model<Api::sum_Results>(second->bytes());
    assert(text&&text->message=="hello Ada"&&number&&number->value==42);
    assert(greeting_calls==1&&sum_calls==1&&router->size()==2);
    auto missing=capability->call(dispatcher,Api::interface_id,9,sum->bytes());
    assert(!missing&&missing.error().code==rpc::ErrorCode::unsupported_method);
    assert(greeting_calls==1&&sum_calls==1);
    std::cout<<"PASS actual generated typed make_router/add consumer\n"
             <<"Observed routes="<<router->size()<<" greeting="<<text->message<<" sum="<<number->value
             <<" greeting_calls="<<greeting_calls<<" sum_calls="<<sum_calls
             <<" response_bytes="<<first->size()+second->size()<<" unknown_route_errors=1\n";
}
