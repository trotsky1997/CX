#include <cx/model/capnp_pipeline_results.hpp>
#include <cassert>
namespace binding=cx::model::capnp::binding_impl;
namespace rpc=cx::model::capnp::rpc;
struct Message {
    std::string text;
    static constexpr auto cx_capnp() {
        return binding::wire_schema(cx::model::capnp::impl::StructLayout{0,1},
            binding::pointer_field<&Message::text>(0,0,cx::model::field<&Message::text>("text")));
    }
};

struct Echo final: rpc::Capability {
    std::expected<cx::Buffer,rpc::Error> call(std::uint64_t,std::uint16_t,cx::Bytes bytes,std::stop_token) override {
        return cx::Buffer::copy(bytes);
    }
};
int main() {
    rpc::CapabilityTable table(1); auto cap=table.insert(std::make_shared<Echo>()); assert(cap);
    rpc::LocalRpcSession session(table); rpc::LocalPipeline pipeline(session,2);
    auto input=binding::encode_model(Message{"hello"}); assert(input);
    auto root=pipeline.submit({*cap,1,0,std::move(*input)}); assert(root);
    auto child=rpc::then_model_result<Message>(pipeline,*root,[&](Message msg)->std::expected<rpc::LocalPipelineCall,rpc::Error>{
        auto bytes=binding::encode_model(Message{msg.text+" world"}); assert(bytes);
        return rpc::LocalPipelineCall{*cap,1,0,std::move(*bytes)};
    });
    assert(child); pipeline.pump(2);
    auto result=rpc::consume_pipeline_result<Message>(pipeline,*child);
    assert(result && result->text=="hello world");
    assert(!rpc::consume_pipeline_result<Message>(pipeline,*child));
}
