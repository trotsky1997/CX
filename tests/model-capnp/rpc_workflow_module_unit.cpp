// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
#include <array>
#if defined(CX_CAPNP_WORKFLOW_REGISTERED)
#include <cx/test/unit.hpp>
#else
#include <cassert>
#define CX_REQUIRE(...) assert((__VA_ARGS__))
#define CX_CHECK(...) assert((__VA_ARGS__))
#endif
#include <iostream>
#include <memory>
#include <type_traits>
import cx.model.capnp.rpc;

#if defined(CX_CAPNP_WORKFLOW_REGISTERED)
CX_TEST("capnp-workflow", "rpc_module_local_echo"){
#else
int main(){
#endif
    namespace cp=cx::model::capnp;namespace rpc=cp::rpc;
    static_assert(!std::is_same_v<rpc::CapabilityRef,rpc::RemoteCapabilityRef>);
    cp::interface_model::Document document;document.file_id=0xcab1e00000000001ULL;document.declaration.name="Service";
    cp::interface_model::Method method;method.name="echo";method.ordinal=0;document.declaration.methods.push_back(method);
    const std::array declarations{document.declaration};auto table=cp::interface_dispatch::build(document,declarations);CX_REQUIRE(table);
    auto bridge=std::make_shared<rpc::MethodTableBridge>(std::move(*table));
    CX_REQUIRE(bridge->bind(9,"Service","echo",rpc::MethodTableBridge::Callback{
        [](auto,auto,cx::Bytes bytes,auto)->std::expected<cx::Buffer,rpc::Error>{return cx::Buffer::copy(bytes);}}));
    rpc::CapabilityTable capabilities(2);auto local=rpc::register_service(capabilities,bridge);CX_REQUIRE(local);
    rpc::CapabilityRefs refs(capabilities,2,2);auto remote=refs.export_capability(3,local->id());CX_REQUIRE(remote);
    rpc::RemoteCapabilityRef token=*remote;CX_REQUIRE(refs.resolve(token));
    rpc::LocalRpcSession session(capabilities);rpc::LocalPipeline pipeline(session,2);rpc::LocalPromiseFanout fanout(pipeline,2);
    const std::array bytes{std::byte{42}};
    auto job=pipeline.submit({local->id(),9,0,cx::Buffer::copy(bytes)});CX_REQUIRE(job&&pipeline.pump()==1);
    auto no_children=fanout.fanout(*job,{});CX_REQUIRE(no_children&&no_children->empty());
    auto result=pipeline.consume(*job);CX_REQUIRE(result);auto value=rpc::take_pipeline_result(std::move(*result));
    CX_REQUIRE(value&&value->bytes().size()==1&&value->bytes()[0]==std::byte{42});
    CX_CHECK(session.pending()==0 && pipeline.size()==0);
    std::cout<<"module_wire_bytes="<<value->bytes().size()<<" value="
             <<std::to_integer<unsigned>(value->bytes()[0])<<" pending="<<session.pending()<<" pipeline="<<pipeline.size();
}
