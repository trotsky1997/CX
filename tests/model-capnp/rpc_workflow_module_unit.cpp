// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
#include <array>
#include <cassert>
#include <memory>
#include <type_traits>
import cx.model.capnp.rpc;

int main(){
    namespace cp=cx::model::capnp;namespace rpc=cp::rpc;
    static_assert(!std::is_same_v<rpc::CapabilityRef,rpc::RemoteCapabilityRef>);
    cp::interface_model::Document document;document.file_id=0xcab1e00000000001ULL;document.declaration.name="Service";
    cp::interface_model::Method method;method.name="echo";method.ordinal=0;document.declaration.methods.push_back(method);
    const std::array declarations{document.declaration};auto table=cp::interface_dispatch::build(document,declarations);assert(table);
    auto bridge=std::make_shared<rpc::MethodTableBridge>(std::move(*table));
    assert(bridge->bind(9,"Service","echo",rpc::MethodTableBridge::Callback{
        [](auto,auto,cx::Bytes bytes,auto)->std::expected<cx::Buffer,rpc::Error>{return cx::Buffer::copy(bytes);}}));
    rpc::CapabilityTable capabilities(2);auto local=rpc::register_service(capabilities,bridge);assert(local);
    rpc::CapabilityRefs refs(capabilities,2,2);auto remote=refs.export_capability(3,local->id());assert(remote);
    rpc::RemoteCapabilityRef token=*remote;assert(refs.resolve(token));
    rpc::LocalRpcSession session(capabilities);rpc::LocalPipeline pipeline(session,2);rpc::LocalPromiseFanout fanout(pipeline,2);
    const std::array bytes{std::byte{42}};
    auto job=pipeline.submit({local->id(),9,0,cx::Buffer::copy(bytes)});assert(job&&pipeline.pump()==1);
    auto no_children=fanout.fanout(*job,{});assert(no_children&&no_children->empty());
    auto result=pipeline.consume(*job);assert(result);auto value=rpc::take_pipeline_result(std::move(*result));
    assert(value&&value->bytes()[0]==std::byte{42});
}
