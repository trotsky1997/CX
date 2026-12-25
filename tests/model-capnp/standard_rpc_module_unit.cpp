// SPDX-License-Identifier: Apache-2.0
#include <cstdint>
#include <expected>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>
import cx.model.capnp.standard.rpc;

namespace cp=cx::model::capnp;
namespace rpc=cp::rpc;
namespace standard=rpc::standard;
struct Greeting {
    std::string message;
    static constexpr auto cx_capnp() {
        return cp::wire_schema({0,1},cp::pointer_field(0,0,cx::model::field<&Greeting::message>("message")));
    }
};
static void require(bool condition,const char* reason) {
    if(!condition) throw std::runtime_error(reason);
}
int main() {
    constexpr std::uint64_t iface=7;
    unsigned calls=0;
    Greeting owned_answer;
    {
        rpc::CapabilityTable table(4);
        auto service=rpc::make_service_method<iface,1,Greeting,Greeting>(
            [&](Greeting request,std::stop_token)->std::expected<Greeting,rpc::Error>{
                ++calls;
                return Greeting{"Hello, "+request.message+"!"};
            });
        auto id=table.insert(service);
        require(bool(id),"local typed greeting service");
        standard::StandardLocalSession session(table,*id);
        auto& client=session.client();
        require(bool(client.bootstrap())&&session.queued()==1,"bootstrap queued");
        auto first=session.pump(1);
        require(first&&*first==1,"one bootstrap message");
        auto ready=session.pump(16);
        require(ready&&*ready==2&&client.state()==standard::StandardClient::State::ready,"return and finish");
        standard::TypedStandardClient<Greeting,Greeting> typed(client,
            [](standard::Payload payload)->standard::ClientResult<Greeting>{
                auto decoded=cp::decode_model<Greeting>(payload.content.bytes());
                if(!decoded) return std::unexpected(standard::ClientError{
                    standard::ClientErrorCode::encoding,"Invalid response"});
                return *decoded;
            });
        auto question=typed.submit(iface,1,Greeting{"module consumer"});
        require(bool(question),"typed request");
        auto pending=typed.consume(*question);
        require(!pending&&pending.error().code==standard::ClientErrorCode::not_ready,"not yet returned");
        std::stop_source stop;stop.request_stop();
        auto stopped=session.pump(16,stop.get_token());
        require(!stopped&&stopped.error().code==standard::ClientErrorCode::canceled&&session.queued()==1&&calls==0,"stop before dispatch");
        auto delivered=session.pump(16);
        require(delivered&&*delivered==2,"call and return");
        auto answer=typed.consume(*question);
        require(answer&&answer->message=="Hello, module consumer!"&&calls==1,"owned response");
        owned_answer=std::move(*answer);
        auto finish=session.pump(16);
        require(bool(finish),"finish delivered");
        auto wrong=typed.submit(iface,2,Greeting{"unused"});
        require(bool(wrong)&&bool(session.pump(16)),"ordinary unknown method reaches server");
        auto rejected=typed.consume(*wrong);
        require(!rejected&&rejected.error().code==standard::ClientErrorCode::remote&&calls==1,"structured remote method error");
        require(bool(session.pump(16)),"finish rejected question");
        session.close();
        require(session.closed()&&session.queued()==0&&bool(table.resolve(*id)),"close retains caller-owned service");
    }
    require(owned_answer.message=="Hello, module consumer!","result survives all session and table ownership");
    std::cout<<"PASS public cx.model.capnp.standard.rpc local typed module\n"
             <<"Observed bootstrap_messages=3 delivered_call_return=2 callbacks="<<calls
             <<" canceled_before_dispatch=1 unknown_method=1 final_queue=0 owned_answer="<<owned_answer.message<<"\n";
}
