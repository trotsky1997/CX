// SPDX-License-Identifier: Apache-2.0
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cx/model/capnp_schema_tools.hpp>
#include <cx/model/capnp_rpc.hpp>
#include <array>
#include <cassert>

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
int main(){
    auto document=schema::describe_nested_descriptor_schema("workflow.capnp",0xcab1e00000000001ULL,{
        {"Child",{{"count",0,{"Int32",{}},{}},{"label",1,{"Text",{}},{}}}},
        {"Record",{{"count",0,{"UInt32",{}},{}},{"name",1,{"Text",{}},{}},{"child",2,{"Child",{}},{}}}}
    });assert(document);
    schema::ModelDescription description;description.document=std::move(*document);description.alias_to_field={{"legacyName","name"}};
    auto layout=schema::layout_document(*description.document);assert(layout);
    auto json=cx::json::parse(R"({"count":1,"legacyName":"owned","child":{"count":5,"label":"nested"}})");assert(json);
    const std::array<std::string_view,1> required{"name"};
    auto input=schema::encode_model_input(*json,description,"Record",required);
    assert(input.input.accepted()&&input.message&&!input.writer_error);
    const std::array<dynamic::PathElement,2> path{std::string("child"),std::string("count")};
    auto patched=dynamic::patch(input.message->bytes(),*layout,"Record",path,cx::json::value(6));assert(patched);
    auto record=cp::decode_model<Record>(patched->bytes());assert(record&&record->name=="owned"&&record->child.count==6);

    cp::interface_model::Document service_document;service_document.file_id=0xcab1e00000000002ULL;
    service_document.declaration.name="Service";cp::interface_model::Method method;method.name="update";method.ordinal=0;
    service_document.declaration.methods.push_back(method);
    const std::array interfaces{service_document.declaration};
    auto method_table=cp::interface_dispatch::build(service_document,interfaces);assert(method_table);
    auto bridge=std::make_shared<rpc::MethodTableBridge>(std::move(*method_table));
    constexpr std::uint64_t interface_id=0xcab1e00000000003ULL;
    auto method_binding=rpc::make_service_method<interface_id,0,Record,Record>(
        [](Record value,std::stop_token)->std::expected<Record,rpc::Error>{value.count+=10;++value.child.count;return value;});
    assert(bridge->bind(interface_id,"Service","update",method_binding));
    rpc::CapabilityTable capabilities(4);auto capability=rpc::register_service(capabilities,bridge);assert(capability);
    rpc::LocalRpcSession session(capabilities);rpc::TypedLocalClient<Record,Record> client(session,*capability);
    auto call=client.submit(interface_id,0,*record);assert(call);assert(session.pump()==1);
    auto response=call->consume();assert(response&&response->count==11&&response->child.count==7&&response->name=="owned");

    rpc::LocalPipeline pipeline(session,8);auto parameters=cp::encode_model(*response);assert(parameters);
    auto parent=pipeline.submit({capability->id(),interface_id,0,std::move(*parameters)});assert(parent);assert(pipeline.pump()==1);
    std::array<rpc::LocalPromiseFanoutContinuation,2> continuations;
    for(std::size_t i=0;i<continuations.size();++i)continuations[i]=[&,i](rpc::QuestionResult result)
        ->std::expected<rpc::LocalPipelineCall,rpc::Error>{
        auto value=rpc::decode_pipeline_result<Record>(std::move(result));if(!value)return std::unexpected(value.error());
        value->count+=static_cast<std::uint32_t>(i);value->name=i==0?"left":"right";
        auto bytes=cp::encode_model(*value);assert(bytes);
        return rpc::LocalPipelineCall{capability->id(),interface_id,0,std::move(*bytes)};
    };
    rpc::LocalPromiseFanout fanout(pipeline,2);auto children=fanout.fanout(*parent,continuations);assert(children&&children->size()==2);
    assert(pipeline.pump(2)==2);
    for(std::size_t i=0;i<children->size();++i){auto value=rpc::consume_typed_local<Record>(pipeline,(*children)[i]);
        assert(value&&value->count==31+i&&value->child.count==9&&value->name==(i==0?"left":"right"));}
    assert(pipeline.size()==0&&session.pending()==0);
}
