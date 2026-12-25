// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_local_rpc.hpp>
#include <cx/model/capnp_service_binding.hpp>
#include <cassert>
#include <iostream>
#include <memory>
#include <vector>

namespace rpc=cx::model::capnp::rpc;
namespace wire=cx::model::capnp;
struct Number {
    std::uint32_t value=0;
    static constexpr auto cx_capnp(){
        return wire::wire_schema({1,0},
            wire::scalar_field(0,0,cx::model::field<&Number::value>("value")));
    }
};
int main() {
    constexpr std::uint64_t iface=7;
    std::vector<std::uint32_t> called;
    auto method=rpc::make_service_method<iface,1,Number,Number>(
        [&](Number request,std::stop_token)->std::expected<Number,rpc::Error>{
            called.push_back(request.value);return Number{request.value+1};
        });
    std::weak_ptr<rpc::Capability> lifetime=method;
    rpc::CapabilityTable table(1);
    auto inserted=table.insert(method);assert(inserted);method.reset();
    auto example=wire::encode_model(Number{1});assert(example);
    rpc::LocalRpcSession::Limits limits;limits.max_pending=3;limits.max_response_bytes=example->size();
    rpc::LocalRpcSession session(table,limits);
    auto submit=[&](std::uint32_t value){
        auto request=wire::encode_model(Number{value});assert(request);
        return session.submit(*inserted,iface,1,std::move(*request));
    };
    auto first=submit(10),second=submit(20),cancelled=submit(30);
    assert(first&&second&&cancelled&&session.pending()==3&&!submit(40));
    auto waiting=session.consume(*second);
    assert(!waiting&&waiting.error().code==rpc::ErrorCode::limit&&session.pending()==3);
    assert(session.cancel(*cancelled)&&!session.cancel(*cancelled));
    // The two queued requests are the only remaining capability table owners.
    assert(table.release(*inserted)&&!lifetime.expired());
    assert(session.pump(1)==1&&!lifetime.expired()&&session.pending()==1);
    assert(session.pump(1)==1&&lifetime.expired()&&session.pending()==0);
    assert((called==std::vector<std::uint32_t>{10,20}));
    auto result=session.consume(*first);assert(result&&result->state==rpc::QuestionState::fulfilled);
    auto response=std::move(*result).take_buffer();
    auto decoded=wire::decode_model<Number>(response.bytes());assert(decoded&&decoded->value==11);
    auto limited=session.consume(*second);assert(limited&&limited->state==rpc::QuestionState::rejected);
    assert(std::move(*limited).take_error().find("budget")!=std::string::npos);
    assert(!session.consume(*first)&&!session.consume(*second)&&!session.consume(*cancelled));
    const auto another=rpc::make_service_method<iface,1,Number,Number>(
        [&](Number request,std::stop_token)->std::expected<Number,rpc::Error>{called.push_back(request.value);return request;});
    auto new_id=table.insert(another);assert(new_id);
    auto new_frame=wire::encode_model(Number{50});assert(new_frame);
    auto queued=session.submit(*new_id,iface,1,std::move(*new_frame));assert(queued&&session.pending()==1);
    session.close();session.close();
    assert(session.closed()&&session.pending()==0&&session.pump()==0&&called.size()==2);
    assert(!session.consume(*queued)&&!session.cancel(*queued));
    assert(table.release(*new_id)&&!table.resolve(*new_id));
    std::cout<<"PASS native LocalRpcSession actual typed queue lifecycle\n"
             <<"Observed callback_first="<<called[0]<<" callback_second="<<called[1]
             <<" typed_response="<<decoded->value<<" response_bytes="<<response.size()
             <<" response_budget="<<limits.max_response_bytes
             <<" queue_limit=1 pending_wait=1 cancelled=1 response_budget_rejected=1"
             <<" retained_owner_released=1 closed_pending=1 final_pending="<<session.pending()<<"\n";
}
