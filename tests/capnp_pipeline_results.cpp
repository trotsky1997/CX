// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_pipeline_results.hpp>
#include <cx/model/capnp_rpc_method_table_bridge.hpp>
#include <array>
#include <cassert>
#include <iostream>
namespace binding=cx::model::capnp::binding_impl;
namespace rpc=cx::model::capnp::rpc;
namespace model=cx::model::capnp::interface_model;
namespace dispatch=cx::model::capnp::interface_dispatch;
struct Message {
    std::string text;
    static constexpr auto cx_capnp() {
        return binding::wire_schema(cx::model::capnp::impl::StructLayout{0,1},
            binding::pointer_field(0,0,cx::model::field<&Message::text>("text")));
    }
};
int main() {
    constexpr std::uint64_t iface=0xabcdef1234567891ULL;
    auto source=model::parse("@0xabcdef1234567890; interface Worker { echo @0 (text :Text) -> (text :Text); append @1 (text :Text) -> (text :Text); }");
    assert(source);
    assert(source->declaration.methods[0].parameters.size()==1&&source->declaration.methods[0].parameters[0].name=="text");
    assert(source->declaration.methods[1].results.size()==1&&source->declaration.methods[1].results[0].name=="text");
    const std::array interfaces{source->declaration};
    auto index=dispatch::build(*source,interfaces);assert(index&&index->entries().size()==2);
    auto bridge=std::make_shared<rpc::MethodTableBridge>(std::move(*index));
    assert(bridge->resolve("Worker","echo").value()==0&&bridge->resolve("Worker","append").value()==1);
    unsigned echoed=0,appended=0,callbacks=0;
    auto echo=rpc::MethodTableBridge::Callback{[&](auto id,auto ordinal,cx::Bytes bytes,std::stop_token)
        ->std::expected<cx::Buffer,rpc::Error>{
        assert(id==iface&&ordinal==0);++echoed;
        return cx::Buffer::copy(bytes);
    }};
    auto append=rpc::MethodTableBridge::Callback{[&](auto id,auto ordinal,cx::Bytes bytes,std::stop_token)
        ->std::expected<cx::Buffer,rpc::Error>{
        assert(id==iface&&ordinal==1);++appended;
        auto value=binding::decode_model<Message>(bytes);assert(value);
        auto result=binding::encode_model(Message{value->text+"!"});assert(result);
        return std::move(*result);
    }};
    assert(bridge->bind(iface,"Worker","echo",echo));
    assert(bridge->bind(iface,"Worker","append",append));
    rpc::CapabilityTable table(1);auto cap=table.insert(bridge);assert(cap);
    rpc::LocalRpcSession session(table);rpc::LocalPipeline pipeline(session,2);
    auto input=binding::encode_model(Message{"hello"});assert(input);
    auto root=pipeline.submit({*cap,iface,0,std::move(*input)});assert(root);
    auto continuation=[&](Message message)->std::expected<rpc::LocalPipelineCall,rpc::Error>{
        ++callbacks;assert(message.text=="hello");
        auto bytes=binding::encode_model(Message{message.text+" world"});assert(bytes);
        return rpc::LocalPipelineCall{*cap,iface,1,std::move(*bytes)};
    };
    auto child=rpc::then_model_result<Message>(pipeline,*root,continuation);
    assert(child&&!rpc::consume_pipeline_result<Message>(pipeline,*root));
    assert(pipeline.pump(2)==2);
    auto result=rpc::consume_pipeline_result<Message>(pipeline,*child);
    assert(result&&result->text=="hello world!"&&echoed==1&&appended==1&&callbacks==1);
    assert(!rpc::consume_pipeline_result<Message>(pipeline,*child));
    assert(pipeline.size()==0&&session.pending()==0);
    input=binding::encode_model(Message{"normal request"});assert(input);
    auto bad=pipeline.submit({*cap,iface,9,std::move(*input)});assert(bad);
    auto follower=rpc::then_model_result<Message>(pipeline,*bad,continuation);assert(follower);
    assert(pipeline.pump(2)==1);
    auto rejected=rpc::consume_pipeline_result<Message>(pipeline,*follower);
    assert(!rejected&&callbacks==1&&echoed==1&&appended==1);
    assert(!rpc::consume_pipeline_result<Message>(pipeline,*follower));
    assert(pipeline.size()==0&&session.pending()==0);
    std::cout<<"PASS actual local interface ordinal and typed owning pipeline\n"
             <<"Observed routes="<<bridge->size()<<" echo_calls="<<echoed<<" append_calls="<<appended
             <<" callbacks="<<callbacks<<" owning_result="<<result->text
             <<" rejected_unknown_routes=1 duplicate_consumes=2 pending="<<session.pending()<<"\n";
}
