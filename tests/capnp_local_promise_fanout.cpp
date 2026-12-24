// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc.hpp>
#include <array>
#include <cassert>
#include <stdexcept>

namespace rpc=cx::model::capnp::rpc;
namespace {
class Echo final:public rpc::Capability {
public:
    unsigned calls=0;
    std::expected<cx::Buffer,rpc::Error> call(std::uint64_t,std::uint16_t,cx::Bytes data,std::stop_token)override{
        ++calls;return cx::Buffer::copy(data);
    }
};
cx::Buffer payload(){const std::array data{std::byte{1},std::byte{2}};return cx::Buffer::copy(data);}
}
int main(){
    rpc::CapabilityTable table(4);auto echo=std::make_shared<Echo>();auto id=table.insert(echo);assert(id);
    rpc::LocalRpcSession session(table);rpc::LocalPipeline pipeline(session,4);rpc::LocalPromiseFanout fanout(pipeline,2);
    auto parent=pipeline.submit({*id,7,0,payload()});assert(parent);assert(pipeline.pump()==1);
    std::array<rpc::LocalPromiseFanoutContinuation,2> callbacks;
    for(std::size_t i=0;i<callbacks.size();++i)callbacks[i]=[&,i](rpc::QuestionResult result)->std::expected<rpc::LocalPipelineCall,rpc::Error>{
        auto bytes=rpc::take_pipeline_result(std::move(result));assert(bytes&&bytes->bytes()[0]==std::byte{1});
        bytes->bytes()[0]=std::byte(static_cast<unsigned char>(i+10));return rpc::LocalPipelineCall{*id,7,0,std::move(*bytes)};
    };
    auto children=fanout.fanout(*parent,callbacks);assert(children&&children->size()==2&&!pipeline.consume(*parent));
    assert(pipeline.pump(2)==2);
    for(std::size_t i=0;i<2;++i){auto result=pipeline.consume((*children)[i]);assert(result);auto bytes=rpc::take_pipeline_result(std::move(*result));
        assert(bytes&&bytes->bytes()[0]==std::byte(static_cast<unsigned char>(i+10)));}
    auto empty_parent=pipeline.submit({*id,7,0,payload()});assert(empty_parent);assert(pipeline.pump()==1);
    assert(fanout.fanout(*empty_parent,{}));assert(pipeline.consume(*empty_parent));
    auto invalid_parent=pipeline.submit({*id,7,0,payload()});assert(invalid_parent);assert(pipeline.pump()==1);
    std::array<rpc::LocalPromiseFanoutContinuation,1> missing{};assert(!fanout.fanout(*invalid_parent,missing));assert(pipeline.consume(*invalid_parent));
    auto failed_parent=pipeline.submit({*id,7,0,payload()});assert(failed_parent);assert(pipeline.pump()==1);
    callbacks[1]=[](rpc::QuestionResult)->std::expected<rpc::LocalPipelineCall,rpc::Error>{throw std::runtime_error("continuation failure");};
    const auto before=echo->calls;auto failed=fanout.fanout(*failed_parent,callbacks);
    assert(!failed&&failed.error().code==rpc::ErrorCode::failed&&pipeline.size()==0&&session.pending()==0&&echo->calls==before);
    // Session capacity fails during the second submission. No child remains queued.
    rpc::LocalRpcSession::Limits limits;limits.max_pending=1;rpc::LocalRpcSession bounded(table,limits);
    rpc::LocalPipeline small(bounded,4);rpc::LocalPromiseFanout limited(small,2);
    auto bounded_parent=small.submit({*id,7,0,payload()});assert(bounded_parent);assert(small.pump()==1);
    callbacks[1]=callbacks[0];auto rejected=limited.fanout(*bounded_parent,callbacks);
    assert(!rejected&&bounded.pending()==0&&small.size()==0);
}
