// SPDX-License-Identifier: Apache-2.0
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cx/model/capnp_schema_tools.hpp>
#include <cx/model/capnp_rpc.hpp>
#include <array>
#if defined(CX_CAPNP_WORKFLOW_REGISTERED)
#include <cx/test/unit.hpp>
#include <cx/test/runner_main.hpp>
#else
#include <cassert>
#define CX_REQUIRE(...) assert((__VA_ARGS__))
#endif
#include <iostream>

namespace cp=cx::model::capnp;
namespace schema=cp::schema;
namespace dynamic=cp::dynamic;
namespace rpc=cp::rpc;
namespace {
struct Child {
    std::int32_t count=0;std::string label;
    static constexpr auto cx_capnp(){return cp::wire_schema({1,1},
        cp::scalar_field(0,0,cx::model::field<&Child::count>("count")),
        cp::pointer_field(1,0,cx::model::field<&Child::label>("label")));}
};
struct Record {
    std::uint32_t count=0;std::string name;Child child;
    static constexpr auto cx_capnp(){return cp::wire_schema({1,2},
        cp::scalar_field(0,0,cx::model::field<&Record::count>("count")),
        cp::pointer_field(1,0,cx::model::field<&Record::name>("name")),
        cp::pointer_field(2,1,cx::model::field<&Record::child>("child")));}
};
}
#if defined(CX_CAPNP_WORKFLOW_REGISTERED)
CX_TEST("capnp-workflow", "descriptor_wire_typed_fanout"){
#else
int main(){
#endif
    auto document=schema::describe_nested_descriptor_schema("workflow.capnp",0xcab1e00000000001ULL,{
        {"Child",{{"count",0,{"Int32",{}},{}},{"label",1,{"Text",{}},{}}}},
        {"Record",{{"count",0,{"UInt32",{}},{}},{"name",1,{"Text",{}},{}},{"child",2,{"Child",{}},{}}}}
    });CX_REQUIRE(document);
    schema::ModelDescription description;description.document=std::move(*document);description.alias_to_field={{"legacyName","name"}};
    auto layout=schema::layout_document(*description.document);CX_REQUIRE(layout);
    auto json=cx::json::parse(R"({"count":1,"legacyName":"owned","child":{"count":5,"label":"nested"}})");CX_REQUIRE(json);
    const std::array<std::string_view,1> required{"name"};
    auto input=schema::encode_model_input(*json,description,"Record",required);
    CX_REQUIRE(input.input.accepted()&&input.message&&!input.writer_error);
    const std::array<dynamic::PathElement,2> path{std::string("child"),std::string("count")};
    auto patched=dynamic::patch(input.message->bytes(),*layout,"Record",path,cx::json::value(6));CX_REQUIRE(patched);
    auto record=cp::decode_model<Record>(patched->bytes());CX_REQUIRE(record&&record->name=="owned"&&record->child.count==6);

    auto service_document=cp::interface_model::parse(
        "@0xcab1e00000000002; interface Service { update @0 (count :UInt32, name :Text, child :Child) -> (count :UInt32, name :Text, child :Child); }");
    CX_REQUIRE(service_document);
    const std::array interfaces{service_document->declaration};
    auto method_table=cp::interface_dispatch::build(*service_document,interfaces);CX_REQUIRE(method_table&&method_table->entries().size()==1);
    auto bridge=std::make_shared<rpc::MethodTableBridge>(std::move(*method_table));
    constexpr std::uint64_t interface_id=0xcab1e00000000003ULL;
    unsigned service_calls=0;
    auto method_binding=rpc::make_service_method<interface_id,0,Record,Record>(
        [&](Record value,std::stop_token)->std::expected<Record,rpc::Error>{++service_calls;value.count+=10;++value.child.count;return value;});
    CX_REQUIRE(bridge->bind(interface_id,"Service","update",method_binding));
    rpc::CapabilityTable capabilities(4);auto capability=rpc::register_service(capabilities,bridge);CX_REQUIRE(capability);
    rpc::LocalRpcSession session(capabilities);rpc::TypedLocalClient<Record,Record> client(session,*capability);
    auto call=client.submit(interface_id,0,*record);CX_REQUIRE(call);
    auto waiting=call->consume();CX_REQUIRE(!waiting&&waiting.error().code==rpc::ErrorCode::limit&&session.pending()==1);
    CX_REQUIRE(session.pump()==1);
    auto response=call->consume();CX_REQUIRE(response&&response->count==11&&response->child.count==7&&response->name=="owned");

    rpc::LocalPipeline pipeline(session,8);auto parameters=cp::encode_model(*response);CX_REQUIRE(parameters);
    auto parent=pipeline.submit({capability->id(),interface_id,0,std::move(*parameters)});CX_REQUIRE(parent);CX_REQUIRE(pipeline.pump()==1);
    std::array<rpc::LocalPromiseFanoutContinuation,2> continuations;
    unsigned fanout_callbacks=0;
    for(std::size_t i=0;i<continuations.size();++i)continuations[i]=[&,i](rpc::QuestionResult result)
        ->std::expected<rpc::LocalPipelineCall,rpc::Error>{
        ++fanout_callbacks;
        auto value=rpc::decode_pipeline_result<Record>(std::move(result));if(!value)return std::unexpected(value.error());
        value->count+=static_cast<std::uint32_t>(i);value->name=i==0?"left":"right";
        auto bytes=cp::encode_model(*value);CX_REQUIRE(bytes);
        return rpc::LocalPipelineCall{capability->id(),interface_id,0,std::move(*bytes)};
    };
    rpc::LocalPromiseFanout fanout(pipeline,2);auto children=fanout.fanout(*parent,continuations);CX_REQUIRE(children&&children->size()==2);
    CX_REQUIRE(pipeline.pump(2)==2);
    for(std::size_t i=0;i<children->size();++i){auto value=rpc::consume_typed_local<Record>(pipeline,(*children)[i]);
        CX_REQUIRE(value&&value->count==31+i&&value->child.count==9&&value->name==(i==0?"left":"right"));}
    CX_REQUIRE(pipeline.size()==0&&session.pending()==0&&service_calls==4&&fanout_callbacks==2);
    // Separate bounded local session: the first child fits, the second cannot
    // be submitted. Rollback must discard the earlier child before dispatch.
    rpc::LocalRpcSession::Limits limits;limits.max_pending=1;
    rpc::LocalRpcSession bounded(capabilities,limits);
    rpc::LocalPipeline small(bounded,4);
    rpc::LocalPromiseFanout limited(small,2);
    parameters=cp::encode_model(*response);CX_REQUIRE(parameters);
    auto bounded_parent=small.submit({capability->id(),interface_id,0,std::move(*parameters)});
    CX_REQUIRE(bounded_parent&&small.pump()==1&&service_calls==5);
    auto rolled_back=limited.fanout(*bounded_parent,continuations);
    CX_REQUIRE(!rolled_back&&rolled_back.error().code==rpc::ErrorCode::limit);
    CX_REQUIRE(small.size()==0&&bounded.pending()==0&&service_calls==5&&fanout_callbacks==4);
    small.close();
    rpc::TypedLocalClient<Record,Record> bounded_client(bounded,*capability);
    {auto abandoned=bounded_client.submit(interface_id,0,*record);CX_REQUIRE(abandoned&&bounded.pump()==1);}
    CX_REQUIRE(service_calls==6&&bounded.pending()==0);
    // A fulfilled response discarded by RAII must not retain the only question slot.
    auto cancelled=bounded_client.submit(interface_id,0,*record);CX_REQUIRE(cancelled&&cancelled->cancel());
    CX_REQUIRE(bounded.pending()==0&&service_calls==6);
    {auto abandoned=bounded_client.submit(interface_id,0,*record);CX_REQUIRE(abandoned);}
    CX_REQUIRE(bounded.pending()==0&&service_calls==6);
    auto last=bounded_client.submit(interface_id,0,*record);CX_REQUIRE(last&&bounded.pump()==1);
    auto final=last->consume();CX_REQUIRE(final&&final->count==11&&final->child.count==7);
    CX_REQUIRE(service_calls==7&&bounded.pending()==0);
    std::cout<<"PASS actual Schema/wire/typed client/bridge/fanout lifecycle\n"
             <<"Observed dynamic_wire_bytes="<<input.message->size()<<" patched_wire_bytes="<<patched->size()
             <<" dispatched="<<service_calls<<" fanout_callbacks="<<fanout_callbacks
             <<" fanout_children=2 rollback_children=1 explicit_cancel=1 fulfilled_raii=1 pending_raii=1"
             <<" final_count="<<final->count<<" final_child="<<final->child.count<<" pending="<<bounded.pending()<<"\n";
}

#if defined(CX_CAPNP_WORKFLOW_REGISTERED)
int main(int argc,char** argv){return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);}
#endif
